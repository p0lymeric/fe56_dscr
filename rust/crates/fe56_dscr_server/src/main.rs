use fe56_dscr_protocol::message;

use clap::Parser;
use clap::ValueEnum;

use futures_util::SinkExt;
use futures_util::StreamExt;

use std::collections::BTreeMap;
use std::collections::HashMap;
use std::collections::VecDeque;
use std::error::Error;
use std::net::SocketAddr;
use std::path::PathBuf;
use std::time::Duration;

use tokio::io::AsyncWriteExt;
use tokio::time;
use tokio::net::TcpListener;
use tokio::net::TcpStream;
use tokio::signal;
use tokio::sync::mpsc;

use tokio_tungstenite::tungstenite;

use tracing::instrument;
use tracing::level_filters::LevelFilter;
use tracing::{trace, debug, info, warn, error};

// A DSCR server implementation
// polymeric 2026

#[derive(Debug)]
struct GlobalConfig {
    // Message parser quirks and controls
    pub parse_quirks: message::MessageParseQuirks,
    // The maximum number of messages to retransmit to a newly connected client
    pub max_message_history: usize,
    // The maximum number of symbols accepted in a M message from a client
    pub max_message_symbols: usize,
    // The start and bottom end of the inclusive range in which to sequence R messages issued by this server
    pub bot_message_seq: i64,
    // The wraparound and top end of the inclusive range in which to sequence R messages issued by this server
    pub top_message_seq: i64,
    // The time period at which WebSocket pings are issued to a client for connection liveness monitoring
    pub ping_watchdog_interval_sec: u64,
    // The number of ping_watchdog_interval_sec periods to wait for a pong before declaring a dead connection and dropping
    pub ping_watchdog_fail_cycles: u64,
    // The maximum number of seconds to wait for a connection to gracefully close while its WebSocket is in CLOSING state before dropping
    pub max_close_timeout_sec: u64,
    // The maximum number of seconds to wait for all connections to gracefully close while the server is shutting down before dropping
    pub max_shutdown_timeout_sec: u64,
    // If Some, path to a file on the local filesystem in which messages will be archived. If None, no such file will be written.
    pub archive_path: Option<PathBuf>,
}

struct ClientFront {
    call_sign: Option<message::IntT>,
    tobox: mpsc::UnboundedSender<tungstenite::Message>,
}

struct ClientBack {
    inbox: mpsc::UnboundedReceiver<tungstenite::Message>,
    ping_outstanding_cycles: u64,
}

struct CoordinatorState {
    client_fronts: HashMap<SocketAddr, ClientFront>,
    peers: BTreeMap<message::IntT, SocketAddr>,
    msgs: VecDeque<message::Message>,
    seq: i64,
    shutting_down: bool,
    message_archive_writer: Option<tokio::io::BufWriter<tokio::fs::File>>,
}

#[derive(Debug)]
enum CoordinatorCommand {
    ConnectionUp { addr: SocketAddr, tobox: mpsc::UnboundedSender<tungstenite::Message> },
    ConnectionDown { addr: SocketAddr },
    SetCallSign { addr: SocketAddr, call_sign: message::IntT, reconnect: bool },
    BroadcastMessage { addr: SocketAddr, items: Vec<message::IntT> },
    Shutdown
}

#[instrument(skip_all)]
async fn coordinator_task(config: &GlobalConfig, mut inbox: mpsc::UnboundedReceiver<CoordinatorCommand>) {
    info!("Started Coordinator");
    let mut coord_state = CoordinatorState {
        client_fronts: HashMap::new(),
        peers: BTreeMap::new(),
        msgs: VecDeque::new(),
        seq: config.bot_message_seq,
        shutting_down: false,
        message_archive_writer: None,
    };

    if let Some(archive_path) = &config.archive_path {
        let file = tokio::fs::OpenOptions::new()
            .append(true)
            .create(true)
            .open(archive_path)
            .await;
        if let Ok(file) = file {
            info!("Opened message archive: {:?}", archive_path);
            let mut writer = tokio::io::BufWriter::new(file);
            let line = format!("{},sup\n", jiff::Timestamp::now());
            let _ = writer.write_all(&line.into_bytes()).await;
            let _ = writer.flush().await;
            coord_state.message_archive_writer = Some(writer);
        } else {
            error!("Failed to open message archive: {:?}", archive_path);
        }
    }

    // During program termination, once the main thread and the last Connection have dropped their mailbox handles,
    // this loop will naturally break. At that time, it's guaranteed that no connection instances remain and no more can be created.
    while let Some(cmd) = inbox.recv().await {
        let now = jiff::Timestamp::now();
        trace!("Received command [{}]: {:?}", now, cmd);
        match cmd {
            CoordinatorCommand::ConnectionUp { addr, tobox } => {
                if coord_state.shutting_down {
                    let _ = tobox.send(tungstenite::Message::Close(Some(tungstenite::protocol::CloseFrame {
                        code: tungstenite::protocol::frame::coding::CloseCode::Away,
                        reason: "server is stopping".into()
                    })));
                }
                coord_state.client_fronts.insert(addr, ClientFront {
                    call_sign: None,
                    tobox,
                });
            },
            CoordinatorCommand::ConnectionDown { addr } => {
                let old_tobox = coord_state.client_fronts.remove(&addr);
                if let Some(tobox) = old_tobox && let Some(call_sign) = tobox.call_sign {
                    if !coord_state.shutting_down && let Some(writer) = &mut coord_state.message_archive_writer {
                        let line = format!("{},off,{}\n", now, call_sign);
                        let _ = writer.write_all(&line.into_bytes()).await;
                        let _ = writer.flush().await;
                    }
                    coord_state.peers.remove(&call_sign);
                }
                if !coord_state.shutting_down {
                    let call_signs_sorted = coord_state.peers.keys().copied().collect::<Vec<message::IntT>>();
                    for (_peer_call_sign, peer_socket) in &coord_state.peers {
                        if let Some(peer) = coord_state.client_fronts.get(peer_socket) {
                            let _ = peer.tobox.send(tungstenite::Message::text(message::Message::CallSignsUpdate(call_signs_sorted.clone()).to_string()));
                        }
                    }
                }
            },
            CoordinatorCommand::SetCallSign { addr, call_sign, reconnect } => {
                if coord_state.shutting_down {
                    continue;
                }
                if let Some(sender) = coord_state.client_fronts.get(&addr) {
                    let sender_call_sign = sender.call_sign;
                    let sender_tobox = sender.tobox.clone();
                    let never_registered = sender_call_sign.is_none();
                    if reconnect && never_registered {
                        let old_entry = coord_state.peers.insert(call_sign, addr);
                        if let Some(old_peer) = old_entry {
                            coord_state.client_fronts.entry(old_peer).and_modify(|x| x.call_sign = None);
                        } else {
                            if let Some(writer) = &mut coord_state.message_archive_writer {
                                let line = format!("{},onn,{}\n", now, call_sign);
                                let _ = writer.write_all(&line.into_bytes()).await;
                                let _ = writer.flush().await;
                            }
                        }
                        coord_state.client_fronts.entry(addr).and_modify(|x| x.call_sign = Some(call_sign));
                        let _ = sender_tobox.send(tungstenite::Message::text(message::Message::ReconnectOk.to_string()));
                    } else if coord_state.peers.contains_key(&call_sign) {
                        if sender_call_sign == Some(call_sign) {
                            let _ = sender_tobox.send(tungstenite::Message::text(message::Message::CallSignOk(call_sign).to_string()));
                        } else {
                            let _ = sender_tobox.send(tungstenite::Message::text(message::Message::CallSignInUse(call_sign).to_string()));
                        }
                    } else {
                        if let Some(call_sign) = sender_call_sign {
                            if let Some(writer) = &mut coord_state.message_archive_writer {
                                let line = format!("{},off,{}\n", now, call_sign);
                                let _ = writer.write_all(&line.into_bytes()).await;
                                let _ = writer.flush().await;
                            }
                            coord_state.peers.remove(&call_sign);
                        }
                        if let Some(writer) = &mut coord_state.message_archive_writer {
                            let line = format!("{},onn,{}\n", now, call_sign);
                            let _ = writer.write_all(&line.into_bytes()).await;
                            let _ = writer.flush().await;
                        }
                        coord_state.client_fronts.entry(addr).and_modify(|x| x.call_sign = Some(call_sign));
                        coord_state.peers.insert(call_sign, addr);
                        let _ = sender_tobox.send(tungstenite::Message::text(message::Message::CallSignOk(call_sign).to_string()));
                        let call_signs_sorted = coord_state.peers.keys().copied().collect::<Vec<message::IntT>>();
                        for (_peer_call_sign, peer_socket) in &coord_state.peers {
                            if let Some(peer) = coord_state.client_fronts.get(peer_socket) {
                                let _ = peer.tobox.send(tungstenite::Message::text(message::Message::CallSignsUpdate(call_signs_sorted.clone()).to_string()));
                            }
                        }
                        if never_registered {
                            for msg in &coord_state.msgs {
                                let _ = sender_tobox.send(tungstenite::Message::text(msg.to_string()));
                            }
                        }
                    }
                }
            },
            CoordinatorCommand::BroadcastMessage { addr, items } => {
                if coord_state.shutting_down {
                    continue;
                }
                if let Some(sender) = coord_state.client_fronts.get(&addr) {
                    if let Some(call_sign) = sender.call_sign {
                        if let Some(writer) = &mut coord_state.message_archive_writer {
                            let mut line = format!("{},msg,{},{}", now, call_sign, coord_state.seq);
                            for s in &items {
                                line.push(',');
                                line.push_str(&s.to_string());
                            }
                            line.push('\n');
                            let _ = writer.write_all(&line.into_bytes()).await;
                            let _ = writer.flush().await;
                        }
                        let r_message = message::Message::ReceivedMessage { call_sign, sequence_num: coord_state.seq, message: items };
                        if coord_state.msgs.len() >= config.max_message_history {
                            coord_state.msgs.pop_front();
                        }
                        coord_state.msgs.push_back(r_message.clone());
                        coord_state.seq = if coord_state.seq == config.top_message_seq { config.bot_message_seq } else {coord_state.seq + 1};
                        for (_peer_call_sign, peer_socket) in &coord_state.peers {
                            if let Some(peer) = coord_state.client_fronts.get(peer_socket) {
                                let _ = peer.tobox.send(tungstenite::Message::text(r_message.to_string()));
                            }
                        }
                    }
                }
            },
            CoordinatorCommand::Shutdown => {
                if coord_state.shutting_down {
                    continue;
                }
                if let Some(writer) = &mut coord_state.message_archive_writer {
                    let line = format!("{},sdn\n", now);
                    let _ = writer.write_all(&line.into_bytes()).await;
                    let _ = writer.flush().await;
                }
                coord_state.shutting_down = true;
                for (_addr, front) in &coord_state.client_fronts {
                    let _ = front.tobox.send(tungstenite::Message::Close(Some(tungstenite::protocol::CloseFrame {
                        code: tungstenite::protocol::frame::coding::CloseCode::Away,
                        reason: "server is stopping".into()
                    })));
                }
            },
        }
    }
    info!("Stopped Coordinator");
}

#[instrument(skip_all, fields(addr = %addr))]
async fn handle_connection(config: &GlobalConfig, coordinator_tobox: mpsc::UnboundedSender<CoordinatorCommand>, raw_stream: TcpStream, addr: SocketAddr) {
    info!("Incoming TCP connection");

    let ws_stream = match tokio_tungstenite::accept_async(raw_stream).await{
        Ok(ws_stream) => {
            info!("WebSocket established");
            ws_stream
        },
        Err(err) => {
            warn!("Error during WebSocket handshake: {:?}", err);
            return;
        }
    };

    // Create a channel with which the coordinator may send WebSockets messages to the connection
    let (tobox, inbox) = mpsc::unbounded_channel();
    coordinator_tobox.send(CoordinatorCommand::ConnectionUp { addr, tobox: tobox.clone() }).expect("Error issuing command to coordinator");

    let mut client_back = ClientBack {
        inbox,
        ping_outstanding_cycles: 0,
    };

    // Split the WebSocket stream into a tx/rx pair
    let (mut outgoing, mut incoming) = ws_stream.split();

    // Connect the coordinator channel to the WebSocket tx channel
    let receive_from_others = async {
        while let Some(msg) = client_back.inbox.recv().await {
            // Send the message and wait for it to be sunk.
            // Stop sending more messages upon receiving a Close message
            let msg_is_close = msg.is_close();
            if let Err(err) = outgoing.send(msg).await {
                debug!("Outgoing socket closed: {}", err);
                break;
            } else if msg_is_close {
                debug!("Sent WebSocket Close message");
                break;
            }
        }
    };

    let mut ping_watchdog_interval = time::interval(Duration::from_secs(config.ping_watchdog_interval_sec));

    let mut wait_for_drain = false;
    tokio::pin!(receive_from_others);
    loop {
        tokio::select! {
            msg_result = incoming.next() => {
                match msg_result{
                    None => {
                        debug!("Incoming socket closed gracefully");
                        break;
                    },
                    Some(Err(err)) => {
                        debug!("Incoming WebSocket errored: {:?}", err);
                        break;
                    },
                    Some(Ok(msg)) => {
                        trace!("Received WebSocket message: {:?}", msg);
                        match msg {
                            tungstenite::Message::Text(utf8_bytes) => {
                                let dscr_message = message::Message::from_str_with_quirks(&utf8_bytes, &config.parse_quirks);
                                if let Ok(dscr_message) = dscr_message {
                                    match dscr_message {
                                        message::Message::SetCallSign { call_sign, reconnect } => {
                                            coordinator_tobox.send(CoordinatorCommand::SetCallSign { addr, call_sign, reconnect }).expect("Error issuing command to coordinator");
                                        },
                                        message::Message::BroadcastMessage(items) => {
                                            if items.len() <= config.max_message_symbols {
                                                coordinator_tobox.send(CoordinatorCommand::BroadcastMessage { addr, items }).expect("Error issuing command to coordinator");
                                            }
                                        },
                                        _ => {}
                                    }
                                }
                            },
                            // tungstenite will implicitly respond to pings
                            tungstenite::Message::Pong(_bytes) => {
                                client_back.ping_outstanding_cycles = 0;
                            },
                            _ => {}
                        }
                    },
                }
            },

            _ = &mut receive_from_others => {
                wait_for_drain = true;
                break;
            },

            _ = ping_watchdog_interval.tick() => {
                if client_back.ping_outstanding_cycles == config.ping_watchdog_fail_cycles {
                    warn!("Timed out waiting for pong");
                    break;
                } else if client_back.ping_outstanding_cycles == 0 {
                    let _ = tobox.send(tungstenite::Message::Ping("".into()));
                    client_back.ping_outstanding_cycles = 1;
                } else {
                    client_back.ping_outstanding_cycles += 1;
                }
            },
        }
    }

    coordinator_tobox.send(CoordinatorCommand::ConnectionDown { addr }).expect("Error issuing command to coordinator");
    if wait_for_drain {
        if time::timeout(Duration::from_secs(config.max_close_timeout_sec), async {
            loop {
                match incoming.next().await {
                    None => {
                        debug!("Incoming socket closed gracefully");
                        break;
                    },
                    Some(Err(err)) => {
                        debug!("Incoming WebSocket errored: {:?}", err);
                        break;
                    },
                    Some(Ok(msg)) => {
                        trace!("Received WebSocket message: {:?}", msg);
                    }
                }
            }
        }).await.is_err() {
            warn!("Timed out before observing client WebSocket Close");
        }
    }
    info!("Connection disconnected");
}

#[derive(Debug, Clone, ValueEnum)]
enum ParserPersonality {
    /// Accept more out-of-spec message format deviations, within reason
    Permissive,
    /// Reject most out-of-spec message format deviations, within reason
    Pedantic,
    /// Match Dixonary's server's message parser behaviour
    DixonaryLike
}

#[derive(Debug, Clone, ValueEnum)]
enum LogVerbosity {
    Off,
    Error,
    Warn,
    Info,
    Debug,
    Trace,
}

#[derive(Debug, Parser)]
#[command(version, about, long_about = None)]
struct Args {
    /// Controls the strictness of the server's message parser
    #[arg(short, long, value_enum, default_value_t = ParserPersonality::DixonaryLike)]
    personality: ParserPersonality,

    /// Logging verbosity
    #[arg(short, long, value_enum, default_value_t = LogVerbosity::Info)]
    verbosity: LogVerbosity,

    /// Path to a file on the local filesystem in which messages would be archived
    #[arg(short, long)]
    pub archive_path: Option<PathBuf>,

    /// Sets the bound IP address and TCP port on which to listen for unencrypted WebSockets connections
    #[arg(default_value_t = "127.0.0.1:3101".to_string())]
    bind_addr: String,
}

#[tokio::main]
async fn main() -> Result<(), Box<dyn Error>> {
    let args = Args::parse();

    // Configure the message parser quirks based on the given personality argument
    let parse_quirks = match args.personality {
        ParserPersonality::Permissive => message::MessageParseQuirks::PERMISSIVE,
        ParserPersonality::Pedantic => message::MessageParseQuirks::PEDANTIC,
        ParserPersonality::DixonaryLike =>  message::MessageParseQuirks::DIXONARY_LIKE,
    };

    // Configure the server
    let config = Box::new(GlobalConfig {
        parse_quirks,
        max_message_history: 10,
        max_message_symbols: 2000,
        bot_message_seq: 0,
        top_message_seq: 511,
        ping_watchdog_interval_sec: 15,
        ping_watchdog_fail_cycles: 2,
        max_close_timeout_sec: 5,
        max_shutdown_timeout_sec: 10,
        archive_path: args.archive_path,
    });

    // Leak and downgrade the Box into a static immutable reference so it can be shared
    let config: &GlobalConfig = Box::leak(config);

    // Configure the logger
    let subscriber = tracing_subscriber::fmt()
        // .compact()
        .with_max_level(match args.verbosity {
            LogVerbosity::Off => LevelFilter::OFF,
            LogVerbosity::Error => LevelFilter::ERROR,
            LogVerbosity::Warn => LevelFilter::WARN,
            LogVerbosity::Info => LevelFilter::INFO,
            LogVerbosity::Debug => LevelFilter::DEBUG,
            LogVerbosity::Trace => LevelFilter::TRACE,
        })
        .finish();
    tracing::subscriber::set_global_default(subscriber)?;

    // Create the event loop and TCP listener we'll accept connections on
    let listener = match TcpListener::bind(&args.bind_addr).await {
        Ok(listener) => {
            info!("Listening on: {}", args.bind_addr);
            listener
        },
        Err(err) => {
            error!("Failed to bind {}: {:?}", args.bind_addr, err);
            return Err(err.into());
        }
    };

    let (coordinator_tobox, coordinator_inbox) = mpsc::unbounded_channel();

    let mut coordinator = tokio::spawn(coordinator_task(&config, coordinator_inbox));

    // Spawn the Coordinator and monitor for new connections
    loop {
        tokio::select! {
            maybe_stream = listener.accept() => {
                if let Ok((stream, addr)) = maybe_stream {
                    tokio::spawn(handle_connection(&config, coordinator_tobox.clone(), stream, addr));
                }
            }
            _ = &mut coordinator => {
                error!("Coordinator task stopped unexpectedly");
                break;
            }
            _ = signal::ctrl_c() => {
                info!("Received process stop request");
                std::mem::drop(listener);
                break;
            }
        }
    }

    if !coordinator.is_finished() {
        let _ = coordinator_tobox.send(CoordinatorCommand::Shutdown);
        std::mem::drop(coordinator_tobox);
        if time::timeout(Duration::from_secs(config.max_shutdown_timeout_sec), &mut coordinator).await.is_err() {
            error!("Timed out trying to stop Coordinator gracefully before process exit");
        }
    }

    Ok(())
}
