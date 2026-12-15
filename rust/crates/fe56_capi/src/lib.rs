use fe56_translation::compiler::Desymbolizer;
use fe56_translation::compiler::DesymbolizerConfig;
use fe56_translation::compiler::DesymbolizerTrace;
use fe56_translation::compiler::Symbolizer;
use fe56_translation::compiler::SymbolizerConfig;
use fe56_translation::compiler::SymbolizerSpan;
use fe56_translation::compiler::SymbolizerToken;
use fe56_translation::compiler::SymbolizerTrace;
use fe56_translation::compiler::mwis::MwisSymbolizer;
use fe56_translation::compiler::reformatter::CReformatterDesymbolizer;
use fe56_translation::compiler::simple::SimpleDesymbolizer;
use fe56_translation::dictionary::Definition;
use fe56_translation::dictionary::DictionaryMut;
use fe56_translation::dictionary::Formatting;
use fe56_translation::dictionary::shadow::ShadowDictionary;

#[derive(Debug, Clone)]
#[repr(C)]
pub struct RVec<T> {
    ptr: *mut T,
    size: usize,
    capacity: usize
}

#[derive(Debug, Clone)]
#[repr(C)]
pub struct RStr {
    ptr: *mut u8,
    size: usize,
    capacity: usize
}

#[unsafe(no_mangle)]
pub extern "C" fn fe56_dictionary_new() -> *mut ShadowDictionary {
    Box::into_raw(Box::new(ShadowDictionary::new()))
}

/// # Safety
///
/// `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
/// `p_word` and `size` must form a valid UTF-8 slice. If `size == 0`, `p_word` may be a null or non-null pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_dictionary_add(p_dictionary: *mut ShadowDictionary, id: i64, p_word: *const u8, size: usize, format: Formatting) -> bool {
    let dictionary = unsafe { &mut *p_dictionary };
    let word = unsafe {
        str::from_utf8_unchecked(if p_word.is_null() {
            &[]
        } else {
            std::slice::from_raw_parts(p_word, size)
        })
    };
    dictionary.add(id, Definition {
        word: word.to_string(),
        desc: "".to_string(),
        format,
    })
}

/// # Safety
///
/// `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_dictionary_remove(p_dictionary: *mut ShadowDictionary, id: i64) -> bool {
    let dictionary = unsafe { &mut *p_dictionary };
    dictionary.remove(id)
}

/// # Safety
///
/// `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_dictionary_set_global_format(p_dictionary: *mut ShadowDictionary, formatting: Formatting) -> bool {
    let dictionary = unsafe { &mut *p_dictionary };
    dictionary.set_global_format(formatting)
}

/// # Safety
///
/// `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_dictionary_free(p_dictionary: *mut ShadowDictionary) {
    unsafe { std::mem::drop(Box::from_raw(p_dictionary)); }
}

#[derive(Debug, Clone)]
#[repr(C)]
pub struct RSymbolized {
    pub tokens: RVec<SymbolizerToken>,
    pub has_error: bool,
    pub traces: RVec<SymbolizerTrace>,
}

/// # Safety
///
/// `p_config` must point to a SymbolizerConfig structure.
/// `p_dictionary` must point to data allocated by `fe56_dictionary_new()`.
/// `p_text` and `size` must form a valid UTF-8 slice. If `size == 0`, `p_text` may be a null or non-null pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_mwis_symbolize(p_config: *const SymbolizerConfig, p_dictionary: *const ShadowDictionary, p_text: *const u8, size: usize) -> RSymbolized {
    let config = unsafe { &*p_config };
    let dictionary = unsafe { &*p_dictionary };
    let text = unsafe {
        str::from_utf8_unchecked(if p_text.is_null() {
            &[]
        } else {
            std::slice::from_raw_parts(p_text, size)
        })
    };

    let symbolized = MwisSymbolizer.symbolize(config, dictionary, text);

    let (tokens_ptr, tokens_size, tokens_capacity) = symbolized.tokens.into_raw_parts();
    let tokens = RVec { ptr: tokens_ptr, size: tokens_size, capacity: tokens_capacity };

    let (traces_ptr, traces_size, traces_capacity) = symbolized.traces.into_raw_parts();
    let traces = RVec { ptr: traces_ptr, size: traces_size, capacity: traces_capacity };

    RSymbolized { tokens, has_error: !symbolized.errors.is_empty(), traces }
}

/// # Safety
///
/// `r_symbolized` must be the value of an `RSymbolized` structure previously returned by `fe56_mwis_symbolize()`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_rsymbolized_free(r_symbolized: RSymbolized) {
    unsafe {
        std::mem::drop(Vec::from_raw_parts(r_symbolized.tokens.ptr, r_symbolized.tokens.size, r_symbolized.tokens.capacity));
        std::mem::drop(Vec::from_raw_parts(r_symbolized.traces.ptr, r_symbolized.traces.size, r_symbolized.traces.capacity));
    }
}

#[derive(Debug, Clone)]
#[repr(C)]
pub struct RDesymbolized {
    text: RStr,
    spans: RVec<SymbolizerSpan<usize>>,
    traces: RVec<DesymbolizerTrace>,
}

/// # Safety
///
/// `p_config` must point to a DesymbolizerConfig structure.
/// `p_dictionary` must point to data allocated by `fe56_dictionary_new()`.
/// `p_arr` and `size` must point to a valid span of `i64`. If `size == 0`, `p_arr` may be a null or non-null pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_reformatter_desymbolize(p_config: *const DesymbolizerConfig, p_dictionary: *const ShadowDictionary, p_arr: *const i64, size: usize) -> RDesymbolized {
    let config = unsafe { &*p_config };
    let dictionary = unsafe { &*p_dictionary };
    let arr = if p_arr.is_null() {
        &[]
    } else {
        unsafe { std::slice::from_raw_parts(p_arr, size) }
    };

    let desymbolized = CReformatterDesymbolizer.desymbolize(config, dictionary, arr);

    let (text_ptr, text_size, text_capacity) = desymbolized.text.into_raw_parts();
    let (spans_ptr, spans_size, spans_capacity) = desymbolized.spans.into_raw_parts();
    let (traces_ptr, traces_size, traces_capacity) = desymbolized.traces.into_raw_parts();

    RDesymbolized {
        text: RStr { ptr: text_ptr, size: text_size, capacity: text_capacity },
        spans: RVec { ptr: spans_ptr, size: spans_size, capacity: spans_capacity },
        traces: RVec { ptr: traces_ptr, size: traces_size, capacity: traces_capacity },
    }
}

/// # Safety
///
/// `p_config` must point to a DesymbolizerConfig structure.
/// `p_dictionary` must point to data allocated by `fe56_dictionary_new()`.
/// `p_arr` and `size` must point to a valid span of `i64`. If `size == 0`, `p_arr` may be a null or non-null pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_simple_desymbolize(p_config: *const DesymbolizerConfig, p_dictionary: *const ShadowDictionary, p_arr: *const i64, size: usize) -> RDesymbolized {
    let config = unsafe { &*p_config };
    let dictionary = unsafe { &*p_dictionary };
    let arr = if p_arr.is_null() {
        &[]
    } else {
        unsafe { std::slice::from_raw_parts(p_arr, size) }
    };

    let desymbolized = SimpleDesymbolizer.desymbolize(config, dictionary, arr);

    let (text_ptr, text_size, text_capacity) = desymbolized.text.into_raw_parts();
    let (spans_ptr, spans_size, spans_capacity) = desymbolized.spans.into_raw_parts();
    let (traces_ptr, traces_size, traces_capacity) = desymbolized.traces.into_raw_parts();

    RDesymbolized {
        text: RStr { ptr: text_ptr, size: text_size, capacity: text_capacity },
        spans: RVec { ptr: spans_ptr, size: spans_size, capacity: spans_capacity },
        traces: RVec { ptr: traces_ptr, size: traces_size, capacity: traces_capacity },
    }
}

/// # Safety
///
/// `r_desymbolized` must be the value of an `RDesymbolized` structure previously returned by `fe56_reformatter_desymbolize()` or `fe56_simple_desymbolize()`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn fe56_rdesymbolized_free(r_desymbolized: RDesymbolized) {
    unsafe {
        std::mem::drop(String::from_raw_parts(r_desymbolized.text.ptr, r_desymbolized.text.size, r_desymbolized.text.capacity));
        std::mem::drop(Vec::from_raw_parts(r_desymbolized.spans.ptr, r_desymbolized.spans.size, r_desymbolized.spans.capacity));
        std::mem::drop(Vec::from_raw_parts(r_desymbolized.traces.ptr, r_desymbolized.traces.size, r_desymbolized.traces.capacity));
    }
}
