; SPDX-FileCopyrightText: 2026 The Ord authors
; SPDX-License-Identifier: Apache-2.0
(line_comment) @comment
(block_comment) @comment
(shebang) @comment
(string_literal) @string
(multiline_string_literal) @string
(character_literal) @string
(escape_sequence) @string.escape
(interpolation) @embedded
(number_literal) @number
(float_literal) @number
((identifier) @constant (#any-of? @constant "true" "false" "null"))
(user_type (identifier) @type)
(class_declaration name: (identifier) @type)
(object_declaration name: (identifier) @type)
(type_alias type: (identifier) @type)
(type_parameter (identifier) @type)
(enum_entry (identifier) @constant)
(function_declaration name: (identifier) @function)
(call_expression . (identifier) @function)
(call_expression . (navigation_expression (identifier) @function .))
(annotation) @attribute
(label) @label
((identifier) @keyword (#any-of? @keyword "break" "continue"))
[ "as" "as?" "by" "catch" "class" "companion" "constructor" "do" "dynamic"
  "else" "enum" "finally" "for" "fun" "get" "if" "import" "in" "!in" "init" "interface" "is"
  "!is" "object" "package" "return" "return@" "set" "super" "super@" "this" "this@" "throw" "try" "typealias" "val"
  "var" "when" "where" "while" ] @keyword
[ "abstract" "actual" "crossinline" "data" "expect" "external" "final" "infix" "inline" "inner"
  "internal" "lateinit" "noinline" "open" "operator" "out" "override" "private" "protected"
  "public" "sealed" "suspend" "tailrec" "vararg" "const" "annotation" ] @keyword
[ "(" ")" "[" "]" "{" "}" "." "," ":" ";" "::" "?" "=" "+" "-" "*" "/" "%" "->" "=="
  "!=" "<" ">" "<=" ">=" "&&" "||" "!" "?:" "!!" "?." ".." "+=" "-=" ] @operator
