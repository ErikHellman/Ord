; SPDX-FileCopyrightText: 2026 The Ord authors
; SPDX-License-Identifier: Apache-2.0
(comment) @comment
(block (identifier) @keyword)
(block (string_lit) @type)
(block (identifier) (identifier) @type)
(attribute (identifier) @property)
(object_elem key: (expression (variable_expr (identifier) @property)))
(object_elem key: (expression (literal_value (string_lit) @property)))
(function_call (identifier) @function)
(get_attr (identifier) @property)
(string_lit) @string
(quoted_template) @string
(heredoc_template) @string
(template_interpolation) @embedded
(template_directive) @embedded
(numeric_lit) @number
(bool_lit) @boolean
(null_lit) @constant
[ "for" "in" "if" "else" "endif" "endfor" ] @keyword
[ (template_interpolation_start) (template_interpolation_end) (template_directive_start)
  (template_directive_end) ] @punctuation.special
[ "=" "." "," ":" "?" "=>" (ellipsis) (block_start) (block_end) (object_start) (object_end)
  (tuple_start) (tuple_end) "(" ")" "[" "]" "+" "-" "*" "/" "%" "==" "!=" "<" ">" "<=" ">="
  "&&" "||" "!" ] @operator
((variable_expr (identifier) @variable.builtin)
 (#any-of? @variable.builtin "var" "local" "data" "module" "path" "each" "count" "self" "terraform"))
(block (string_lit) @type)
(object_elem key: (expression (literal_value (string_lit) @property)))
