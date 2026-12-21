(line_comment) @comment
(block_comment) @comment

(string_literal) @string
(c_string_literal) @string.special
(char_literal) @string
(integer_literal) @number
(float_literal) @number
(boolean_literal) @boolean
(null_literal) @constant.builtin

(identifier) @variable

(module_declaration
  (module_path
    (identifier) @module))

(import_declaration
  (module_path
    (identifier) @module))

(import_declaration
  language: (identifier) @module)

(attribute) @attribute

[
  "module" "import" "as" "pub" "fn" "extern" "struct" "enum" "interface"
  "extend" "const" "type" "distinct" "test" "let" "var" "defer" "errdefer"
  "if" "else" "match" "for" "in" "while" "loop" "break" "continue"
  "return" "try" "mut" "raw" "unsafe" "static" "move" "as"
] @keyword

"self" @variable.special

(self_expression) @variable.special

(parameter
  name: (identifier) @variable.parameter)

(generic_parameter
  name: (identifier) @type.parameter)

(function_item
  name: (identifier) @function)

(extern_function_item
  name: (identifier) @function)

(field_declaration
  name: (identifier) @property)

(field_expression
  name: (identifier) @property)

(field_initializer
  name: (identifier) @property)

(field_pattern
  name: (identifier) @property)

(call_expression
  function: (identifier) @function.call)

(call_expression
  function: (field_expression
    name: (identifier) @function.member.call))

(call_expression
  function: (generic_function
    name: (module_path
      (identifier) @function.call)))

(struct_item
  name: (identifier) @type)

(enum_item
  name: (identifier) @type)

(interface_item
  name: (identifier) @type)

(type_alias_declaration
  name: (identifier) @type)

(struct_expression
  name: (module_path
    (identifier) @type))

(enum_variant
  name: (identifier) @variant)

(const_declaration
  name: (identifier) @constant)

(path_type
  (module_path
    (identifier) @type))

((path_type
  (module_path
    (identifier) @type.builtin))
  (#any-of? @type.builtin
    "i8" "i16" "i32" "i64" "isize"
    "u8" "u16" "u32" "u64" "usize"
    "f32" "f64" "bool" "void" "char" "str"
    "c_int" "c_uint" "c_long" "c_ulong" "c_char" "c_void" "c_string_view" "string_view"))

(label) @label

[
  "=" "+=" "-=" "*=" "/=" "%=" "&=" "|=" "^=" "<<=" ">>="
  "+" "-" "*" "/" "%" "<<" ">>" "==" "!=" "<" "<=" ">" ">="
  "&&" "||" "&" "|" "^" "!" "~" "->" "=>" ".."
] @operator

["(" ")" "[" "]" "{" "}" "<" ">"] @punctuation.bracket
["," ":" ";" "." "@"] @punctuation.delimiter
