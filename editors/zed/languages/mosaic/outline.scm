(module_declaration
  "module" @context
  (module_path
    (identifier) @name)) @item

(function_item
  "fn" @context
  name: (identifier) @name) @item

(extern_function_item
  "extern" @context
  "fn" @context
  name: (identifier) @name) @item

(struct_item
  "struct" @context
  name: (identifier) @name) @item

(enum_item
  "enum" @context
  name: (identifier) @name) @item

(enum_variant
  name: (identifier) @name) @item

(interface_item
  "interface" @context
  name: (identifier) @name) @item

(extend_item
  "extend" @context
  target: (_) @name) @item

(const_declaration
  "const" @context
  name: (identifier) @name) @item

(type_alias_declaration
  "type" @context
  name: (identifier) @name) @item

(test_item
  "test" @context
  name: (string_literal) @name) @item

(field_declaration
  name: (identifier) @name) @item

(line_comment) @annotation
