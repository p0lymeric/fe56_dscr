# Fe56 DSCR Server

## Architecture
A Coordinator task manages the global list of DSCR peers and is responsible for:
- tracking the callsign to socket map
- issuing DSCR messages to each Connection

Connection tasks represent each connection instance to the server, which manage:
- decoding DSCR messages within incoming WebSocket messages
- issuing commands to the Coordinator
- issuing outgoing WebSocket messages
- handling generic WebSocket lifecycle and control messages

## Shutdown procedure
1. Main thread
    - Upon receiving a stop signal:
        - Stop accepting new TCP connections.
        - Issue Shutdown to Coordinator, then drop handle to the Coordinator's command mailbox.
        - Terminate program once Coordinator is finished or until max_shutdown_timeout_sec has elapsed.
2. Coordinator
    - Upon receiving the Shutdown command:
        - Set a shutting_down flag.
        - Issue WebSocket Close to all known Connections.
        - Cease to issue DSCR message related traffic.
        - Continue to process future ConnectionUps but immediately issue a WebSocket Close to such Connections.
        - Remain alive until all handles to the command mailbox are dropped.
3. Each Connection
    - Upon receiving an outgoing WebSocket Close message:
        - Stop decoding DSCR text messages and stops issuing pings.
        - Continue pumping WebSocket until the Client issues a Close or max_close_timeout_sec has elapsed.
    - Newly opened Connections that have not yet become WebSocket connections will receive a WebSocket Close messaage after sending ConnectionUp.
    - Connections that were in a client-initiated CLOSING state prior to Shutdown will receive a redundant Close from the Coordinator, which will be filtered by Tungstenite.
