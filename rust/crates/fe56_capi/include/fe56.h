#pragma once

/* This is an auto-generated file, created by cbindgen. */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef enum Fe56SpacingKind {
    None = 0,
    Space = 1,
    Newline = 2,
    TwoNewline = 3,
} Fe56SpacingKind;

typedef struct Fe56ShadowDictionary Fe56ShadowDictionary;

typedef struct Fe56Formatting {
    enum Fe56SpacingKind before;
    enum Fe56SpacingKind after;
    bool break_on_double;
} Fe56Formatting;
#define Fe56Formatting_DIGIT (Fe56Formatting){ .before = None, .after = None, .break_on_double = false }
#define Fe56Formatting_DEFAULT (Fe56Formatting){ .before = Space, .after = Newline, .break_on_double = false }

typedef int64_t Fe56SymbolT;

typedef struct Fe56SymbolizerSpan_usize {
    uintptr_t start;
    uintptr_t end;
} Fe56SymbolizerSpan_usize;

typedef struct Fe56SymbolizerToken {
    Fe56SymbolT id;
    struct Fe56SymbolizerSpan_usize span;
} Fe56SymbolizerToken;

typedef struct Fe56RVec_SymbolizerToken {
    struct Fe56SymbolizerToken *ptr;
    uintptr_t size;
    uintptr_t capacity;
} Fe56RVec_SymbolizerToken;

typedef enum Fe56SymbolizerTraceKind_Tag {
    Token,
    TokenBig,
    TokenAmbiguousAlt,
    TokenAmbiguous,
    Unconsumed,
    Whitespace,
} Fe56SymbolizerTraceKind_Tag;

typedef struct Fe56Token_Body {
    Fe56SymbolT id;
} Fe56Token_Body;

typedef struct Fe56TokenAmbiguousAlt_Body {
    Fe56SymbolT id;
    Fe56SymbolT id_alt;
    struct Fe56SymbolizerSpan_usize span_alt;
} Fe56TokenAmbiguousAlt_Body;

typedef struct Fe56TokenAmbiguous_Body {
    Fe56SymbolT id;
} Fe56TokenAmbiguous_Body;

typedef struct Fe56SymbolizerTraceKind {
    Fe56SymbolizerTraceKind_Tag tag;
    union {
        Fe56Token_Body token;
        Fe56TokenAmbiguousAlt_Body token_ambiguous_alt;
        Fe56TokenAmbiguous_Body token_ambiguous;
    };
} Fe56SymbolizerTraceKind;

typedef struct Fe56SymbolizerTrace {
    struct Fe56SymbolizerSpan_usize span;
    struct Fe56SymbolizerTraceKind kind;
} Fe56SymbolizerTrace;

typedef struct Fe56RVec_SymbolizerTrace {
    struct Fe56SymbolizerTrace *ptr;
    uintptr_t size;
    uintptr_t capacity;
} Fe56RVec_SymbolizerTrace;

typedef struct Fe56RSymbolized {
    struct Fe56RVec_SymbolizerToken tokens;
    bool has_error;
    struct Fe56RVec_SymbolizerTrace traces;
} Fe56RSymbolized;

typedef struct Fe56SymbolizerConfig {
    bool case_sensitive;
    bool packed_number;
} Fe56SymbolizerConfig;

typedef struct Fe56RStr {
    uint8_t *ptr;
    uintptr_t size;
    uintptr_t capacity;
} Fe56RStr;

typedef struct Fe56RVec_SymbolizerSpan_usize {
    struct Fe56SymbolizerSpan_usize *ptr;
    uintptr_t size;
    uintptr_t capacity;
} Fe56RVec_SymbolizerSpan_usize;

typedef enum Fe56DesymbolizerTraceKind_Tag {
    Known,
    Unknown,
    WhitespaceOrEmptySep,
} Fe56DesymbolizerTraceKind_Tag;

typedef struct Fe56Known_Body {
    Fe56SymbolT id;
} Fe56Known_Body;

typedef struct Fe56Unknown_Body {
    Fe56SymbolT id;
} Fe56Unknown_Body;

typedef struct Fe56DesymbolizerTraceKind {
    Fe56DesymbolizerTraceKind_Tag tag;
    union {
        Fe56Known_Body known;
        Fe56Unknown_Body unknown;
    };
} Fe56DesymbolizerTraceKind;

typedef struct Fe56DesymbolizerTrace {
    struct Fe56SymbolizerSpan_usize span;
    struct Fe56DesymbolizerTraceKind kind;
} Fe56DesymbolizerTrace;

typedef struct Fe56RVec_DesymbolizerTrace {
    struct Fe56DesymbolizerTrace *ptr;
    uintptr_t size;
    uintptr_t capacity;
} Fe56RVec_DesymbolizerTrace;

typedef struct Fe56RDesymbolized {
    struct Fe56RStr text;
    struct Fe56RVec_SymbolizerSpan_usize spans;
    struct Fe56RVec_DesymbolizerTrace traces;
} Fe56RDesymbolized;

typedef struct Fe56DesymbolizerConfig {
    bool display_bare_id_form;
} Fe56DesymbolizerConfig;

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

struct Fe56ShadowDictionary *fe56_dictionary_new(void);

/**
 * # Safety
 *
 * `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
 * `p_word` and `size` must form a valid UTF-8 slice. If `size == 0`, `p_word` may be a null or non-null pointer.
 */
bool fe56_dictionary_add(struct Fe56ShadowDictionary *p_dictionary,
                         int64_t id,
                         const uint8_t *p_word,
                         uintptr_t size,
                         struct Fe56Formatting format);

/**
 * # Safety
 *
 * `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
 */
bool fe56_dictionary_remove(struct Fe56ShadowDictionary *p_dictionary, int64_t id);

/**
 * # Safety
 *
 * `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
 */
bool fe56_dictionary_set_global_format(struct Fe56ShadowDictionary *p_dictionary,
                                       struct Fe56Formatting formatting);

/**
 * # Safety
 *
 * `p_dictionary` must point to mutable data allocated by `fe56_dictionary_new()`.
 */
void fe56_dictionary_free(struct Fe56ShadowDictionary *p_dictionary);

/**
 * # Safety
 *
 * `p_config` must point to a SymbolizerConfig structure.
 * `p_dictionary` must point to data allocated by `fe56_dictionary_new()`.
 * `p_text` and `size` must form a valid UTF-8 slice. If `size == 0`, `p_text` may be a null or non-null pointer.
 */
struct Fe56RSymbolized fe56_mwis_symbolize(const struct Fe56SymbolizerConfig *p_config,
                                           const struct Fe56ShadowDictionary *p_dictionary,
                                           const uint8_t *p_text,
                                           uintptr_t size);

/**
 * # Safety
 *
 * `r_symbolized` must be the value of an `RSymbolized` structure previously returned by `fe56_mwis_symbolize()`.
 */
void fe56_rsymbolized_free(struct Fe56RSymbolized r_symbolized);

/**
 * # Safety
 *
 * `p_config` must point to a DesymbolizerConfig structure.
 * `p_dictionary` must point to data allocated by `fe56_dictionary_new()`.
 * `p_arr` and `size` must point to a valid span of `i64`. If `size == 0`, `p_arr` may be a null or non-null pointer.
 */
struct Fe56RDesymbolized fe56_reformatter_desymbolize(const struct Fe56DesymbolizerConfig *p_config,
                                                      const struct Fe56ShadowDictionary *p_dictionary,
                                                      const int64_t *p_arr,
                                                      uintptr_t size);

/**
 * # Safety
 *
 * `p_config` must point to a DesymbolizerConfig structure.
 * `p_dictionary` must point to data allocated by `fe56_dictionary_new()`.
 * `p_arr` and `size` must point to a valid span of `i64`. If `size == 0`, `p_arr` may be a null or non-null pointer.
 */
struct Fe56RDesymbolized fe56_simple_desymbolize(const struct Fe56DesymbolizerConfig *p_config,
                                                 const struct Fe56ShadowDictionary *p_dictionary,
                                                 const int64_t *p_arr,
                                                 uintptr_t size);

/**
 * # Safety
 *
 * `r_desymbolized` must be the value of an `RDesymbolized` structure previously returned by `fe56_reformatter_desymbolize()` or `fe56_simple_desymbolize()`.
 */
void fe56_rdesymbolized_free(struct Fe56RDesymbolized r_desymbolized);

#ifdef __cplusplus
}  // extern "C"
#endif  // __cplusplus
