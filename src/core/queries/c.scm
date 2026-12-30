; SPDX-FileCopyrightText: 2026 The Ord authors
; SPDX-License-Identifier: Apache-2.0
[ "(" ")" "[" "]" "{" "}" "," ":" "?" ] @punctuation
[ "!" "|" "^" "~" "<<" ">>" "<=" ">=" "%" "/" "*=" "/=" "%=" "|=" "&=" "^=" "<<=" ">>=" ] @operator
(true) @constant
(false) @constant
(escape_sequence) @string.escape
