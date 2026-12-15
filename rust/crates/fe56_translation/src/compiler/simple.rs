use super::*;

// Compiler implementation that emits translations with words separated by single spaces
// polymeric 2026

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SimpleDesymbolizer;

impl Desymbolizer for SimpleDesymbolizer {
    fn desymbolize(&self, config: &DesymbolizerConfig, dictionary: &dyn dictionary::Dictionary, input: &[dictionary::SymbolT]) -> Desymbolized {
        let mut first_token = true;

        let mut text = String::new();
        let mut spans = Vec::with_capacity(input.len());
        let mut traces = Vec::with_capacity(if input.is_empty() { 0 } else { input.len() * 2 - 1 });

        for &symbol in input {
            let is_digit = symbol >= 0;
            let def = if is_digit { None } else { dictionary.get(symbol) };

            if !first_token {
                let start = text.len();
                let _ = write!(text, " ");
                traces.push(DesymbolizerTrace { span: (start..text.len()).into(), kind: DesymbolizerTraceKind::WhitespaceOrEmptySep });
            }
            first_token = false;

            let start = text.len();
            let kind = if is_digit {
                let _ = write!(text, "{}", symbol);
                DesymbolizerTraceKind::Known { id: symbol }
            } else if let Some(entry) = def {
                let _ = write!(text, "{}", entry.word.as_str());
                DesymbolizerTraceKind::Known { id: symbol }
            } else {
                if config.display_bare_id_form {
                    let _ = write!(text, "|{}", symbol);
                } else {
                    let _ = write!(text, "@{}_UNDEF", symbol);
                }
                DesymbolizerTraceKind::Unknown { id: symbol }
            };
            let span = SymbolizerSpan::from(start..text.len());
            spans.push(span);
            traces.push(DesymbolizerTrace { span, kind });
        }

        Desymbolized { text, spans, traces }
    }
}
