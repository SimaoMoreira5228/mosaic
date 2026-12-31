// NOTE: Highlighting and structural queries only; compiler/front is the source of truth.

const PREC = {
  ASSIGN: 1,
  RANGE: 2,
  OR: 3,
  AND: 4,
  COMPARE: 5,
  BIT_OR: 6,
  BIT_XOR: 7,
  BIT_AND: 8,
  SHIFT: 9,
  ADD: 10,
  MUL: 11,
  CAST: 12,
  UNARY: 13,
  POSTFIX: 14,
  CALL: 15,
};

const ASSIGNMENT_OPERATORS = [
  '=',
  '+=',
  '-=',
  '*=',
  '/=',
  '%=',
  '&=',
  '|=',
  '^=',
  '<<=',
  '>>=',
];

const BINARY_LEVELS = [
  [PREC.OR, ['||']],
  [PREC.AND, ['&&']],
  [PREC.COMPARE, ['==', '!=', '<', '<=', '>', '>=']],
  [PREC.BIT_OR, ['|']],
  [PREC.BIT_XOR, ['^']],
  [PREC.BIT_AND, ['&']],
  [PREC.SHIFT, ['<<', '>>']],
  [PREC.ADD, ['+', '-']],
  [PREC.MUL, ['*', '/', '%']],
];

const MODIFIERS = ['static', 'unsafe', 'const'];

function commaSep1(rule) {
  return seq(rule, repeat(seq(',', rule)));
}

function commaSep(rule) {
  return optional(commaSep1(rule));
}

function blockBody($) {
  return seq(repeat($._statement), optional($._expression));
}

module.exports = grammar({
  name: 'mosaic',

  word: $ => $.identifier,

  extras: $ => [
    /\s/,
    $.line_comment,
    $.block_comment,
  ],

  conflicts: $ => [
    [$.call_expression],
    [$.module_path],
    [$.module_path, $._expression],
    [$.module_path, $.bound_function_type],
  ],

  rules: {
    source_file: $ => seq(
      optional($.module_declaration),
      repeat(choice($.import_declaration, $._item)),
    ),

    // ---------------------------------------------------------------------
    // Module and imports

    module_declaration: $ => seq(repeat($.attribute), 'module', $.module_path, ';'),

    import_declaration: $ => seq(
      optional('pub'),
      'import',
      choice(
        seq(
          field('language', $.identifier),
          $.string_literal,
          optional(seq('with', $.string_literal)),
        ),
        $.module_path,
      ),
      optional(seq('as', $.identifier)),
      optional($.strip_prefix_clause),
      ';',
    ),

    strip_prefix_clause: $ => seq(
      $.identifier,
      '(',
      $.string_literal,
      ')',
    ),

    module_path: $ => seq(
      $.identifier,
      repeat(seq('.', $.identifier)),
    ),

    // ---------------------------------------------------------------------
    // Items

    _item: $ => choice(
      $.extern_function_item,
      $.function_item,
      $.struct_item,
      $.attribute_item,
      $.generator_item,
      $.enum_item,
      $.interface_item,
      $.extend_item,
      $.const_declaration,
      $.type_alias_declaration,
      $.test_item,
    ),

    attribute: $ => seq(
      '@',
      $.module_path,
      optional($.attribute_arguments),
    ),

    attribute_arguments: $ => seq(
      '(',
      commaSep($._expression),
      optional(','),
      ')',
    ),

    function_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      repeat(choice(...MODIFIERS)),
      'fn',
      field('name', $.identifier),
      optional($.generic_parameters),
      field('parameters', $.parameters),
      optional(seq('->', field('return_type', $._type))),
      choice(field('body', $.block), ';'),
    ),

    extern_function_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'extern',
      $.string_literal,
      'fn',
      field('name', $.identifier),
      optional($.generic_parameters),
      field('parameters', $.parameters),
      optional(seq('->', field('return_type', $._type))),
      ';',
    ),

    parameters: $ => seq(
      '(',
      commaSep(choice($.self_parameter, $.parameter)),
      optional(','),
      ')',
    ),

    self_parameter: $ => choice(
      'self',
      seq('&', 'self'),
      seq('&', 'mut', 'self'),
    ),

    parameter: $ => seq(
      field('name', $.identifier),
      ':',
      field('type', $._type),
      optional(seq('=', field('default', $._expression))),
    ),

    struct_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'struct',
      field('name', $.identifier),
      optional($.generic_parameters),
      optional($.conformance),
      '{',
      repeat(choice($.field_declaration, $.function_item)),
      '}',
    ),

    attribute_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'attribute',
      field('name', $.identifier),
      optional($.generic_parameters),
      '{',
      repeat($.field_declaration),
      '}',
    ),

    generator_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'generator',
      field('name', $.identifier),
      optional($.generic_parameters),
      field('parameters', $.parameters),
      optional(seq('->', field('return_type', $._type))),
      choice(field('body', $.block), ';'),
    ),

    conformance: $ => seq(
      ':',
      commaSep1($._type),
    ),

    field_declaration: $ => seq(
      repeat($.attribute),
      optional('pub'),
      field('name', $.identifier),
      ':',
      field('type', $._type),
      ';',
    ),

    enum_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'enum',
      field('name', $.identifier),
      optional($.generic_parameters),
      optional($.conformance),
      '{',
      commaSep($.enum_variant),
      optional(','),
      '}',
    ),

    enum_variant: $ => seq(
      field('name', $.identifier),
      optional(choice($.variant_parameters, $.variant_fields)),
    ),

    variant_parameters: $ => seq(
      '(',
      commaSep($._type),
      optional(','),
      ')',
    ),

    variant_fields: $ => seq(
      '{',
      commaSep(seq(
        field('name', $.identifier),
        ':',
        field('type', $._type),
      )),
      optional(','),
      '}',
    ),

    interface_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'interface',
      field('name', $.identifier),
      optional($.generic_parameters),
      optional($.conformance),
      '{',
      repeat($.function_item),
      '}',
    ),

    extend_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'extend',
      optional($.generic_parameters),
      field('target', $._type),
      optional($.conformance),
      '{',
      repeat($.function_item),
      '}',
    ),

    const_declaration: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'const',
      field('name', $.identifier),
      ':',
      field('type', $._type),
      '=',
      field('value', $._expression),
      ';',
    ),

    type_alias_declaration: $ => seq(
      repeat($.attribute),
      optional('pub'),
      optional('distinct'),
      'type',
      field('name', $.identifier),
      '=',
      field('value', $._type),
      ';',
    ),

    test_item: $ => seq(
      repeat($.attribute),
      optional('pub'),
      'test',
      field('name', $.string_literal),
      field('body', $.block),
    ),

    // ---------------------------------------------------------------------
    // Generics

    generic_parameters: $ => seq(
      '<',
      commaSep1($.generic_parameter),
      optional(','),
      '>',
    ),

    generic_parameter: $ => choice(
      seq('const', field('name', $.identifier), ':', field('type', $._type)),
      seq(field('name', $.identifier), optional($.bounds)),
    ),

    bounds: $ => seq(
      ':',
      prec.left(seq(
        $._type,
        repeat(seq('+', $._type)),
      )),
    ),

    generic_arguments: $ => seq(
      '<',
      commaSep1(choice($._type, $.const_argument)),
      optional(','),
      '>',
    ),

    const_argument: $ => choice(
      $._literal,
      seq('-', choice($.integer_literal, $.float_literal)),
    ),

    // ---------------------------------------------------------------------
    // Types

    _type: $ => choice(
      $.reference_type,
      $.array_type,
      $._atom_type,
    ),

    _atom_type: $ => choice(
      $.tuple_type,
      $.raw_type,
      $.function_type,
      $.bound_function_type,
      $.path_type,
    ),

    tuple_type: $ => seq(
      '(',
      $._type,
      repeat1(seq(',', $._type)),
      optional(','),
      ')',
    ),

    reference_type: $ => seq(
      '&',
      optional('mut'),
      field('type', $._type),
    ),

    raw_type: $ => seq(
      'raw',
      '<',
      field('type', $._type),
      '>',
    ),

    function_type: $ => seq(
      'fn',
      '(',
      commaSep($._type),
      optional(','),
      ')',
      optional(seq('->', field('return_type', $._type))),
    ),

    bound_function_type: $ => seq(
      field('name', $.identifier),
      '(',
      commaSep($._type),
      optional(','),
      ')',
      optional(seq('->', field('return_type', $._type))),
    ),

    path_type: $ => prec.right(seq(
      $.module_path,
      optional($.generic_arguments),
    )),

    array_type: $ => prec.right(1, seq(
      field('element', $._atom_type),
      repeat1(seq(
        '[',
        field('length', $._expression),
        ']',
      )),
    )),

    // ---------------------------------------------------------------------
    // Patterns

    _pattern: $ => choice(
      $.wildcard_pattern,
      $.literal_pattern,
      $.reference_pattern,
      $.tuple_pattern,
      $.variant_pattern,
      $.struct_pattern,
      $.path_pattern,
      $.binding_pattern,
      $.or_pattern,
    ),

    wildcard_pattern: _ => '_',

    literal_pattern: $ => choice(
      $._literal,
      seq('-', choice($.integer_literal, $.float_literal)),
    ),

    binding_pattern: $ => seq(
      optional('mut'),
      field('name', $.identifier),
    ),

    reference_pattern: $ => seq(
      '&',
      optional('mut'),
      field('name', $.identifier),
    ),

    path_pattern: $ => seq(
      $.identifier,
      repeat1(seq('.', $.identifier)),
    ),

    tuple_pattern: $ => seq(
      '(',
      $._pattern,
      repeat1(seq(',', $._pattern)),
      optional(','),
      ')',
    ),

    variant_pattern: $ => seq(
      field('path', $.module_path),
      '(',
      commaSep($._pattern),
      optional(','),
      ')',
    ),

    struct_pattern: $ => seq(
      field('path', $.module_path),
      '{',
      optional(seq(commaSep1($.field_pattern), optional(','))),
      optional('..'),
      '}',
    ),

    field_pattern: $ => seq(
      field('name', $.identifier),
      optional(seq(':', $._pattern)),
    ),

    or_pattern: $ => prec.left(seq(
      $._pattern,
      '|',
      $._pattern,
    )),

    // ---------------------------------------------------------------------
    // Statements

    block: $ => seq(
      '{',
      blockBody($),
      '}',
    ),

    _statement: $ => choice(
      $.let_declaration,
      $.var_declaration,
      $.defer_statement,
      $.errdefer_statement,
      $._item,
      seq($._statement_expression, ';'),
      prec(1, $._block_expression),
      ';',
    ),

    _statement_expression: $ => choice(
      $.assignment_expression,
      $.range_expression,
      $.binary_expression,
      $.cast_expression,
      $.unary_expression,
      $.try_expression,
      $.call_expression,
      $.index_expression,
      $.field_expression,
      $.struct_expression,
      $.identifier,
      $.self_expression,
      $._literal,
      $.parenthesized_expression,
      $.tuple_expression,
      $.array_expression,
      $.return_expression,
      $.break_expression,
      $.continue_expression,
    ),

    let_declaration: $ => seq(
      'let',
      field('pattern', $._pattern),
      optional(seq(':', field('type', $._type))),
      '=',
      field('value', $._expression),
      repeat($.attribute),
      ';',
    ),

    var_declaration: $ => seq(
      'var',
      field('pattern', $._pattern),
      optional(seq(':', field('type', $._type))),
      optional(seq('=', field('value', $._expression))),
      repeat($.attribute),
      ';',
    ),

    defer_statement: $ => prec.right(seq(
      'defer',
      $._expression,
      optional(';'),
    )),

    errdefer_statement: $ => prec.right(seq(
      'errdefer',
      $._expression,
      optional(';'),
    )),

    // ---------------------------------------------------------------------
    // Expressions

    _expression: $ => choice(
      $.assignment_expression,
      $.range_expression,
      $.binary_expression,
      $.cast_expression,
      $.unary_expression,
      $.try_expression,
      $.call_expression,
      $.index_expression,
      $.field_expression,
      $.struct_expression,
      $.identifier,
      $.self_expression,
      $._literal,
      $.parenthesized_expression,
      $.tuple_expression,
      $.array_expression,
      $._block_expression,
      $.return_expression,
      $.break_expression,
      $.continue_expression,
    ),

    _block_expression: $ => choice(
      $.block,
      $.unsafe_block,
      $.if_expression,
      $.match_expression,
      $.while_expression,
      $.loop_expression,
      $.for_expression,
      $.labeled_expression,
    ),

    assignment_expression: $ => prec.right(PREC.ASSIGN, seq(
      field('left', $._expression),
      field('operator', choice(...ASSIGNMENT_OPERATORS)),
      field('right', $._expression),
    )),

    range_expression: $ => prec.left(PREC.RANGE, seq(
      optional($._expression),
      '..',
      optional($._expression),
    )),

    binary_expression: $ => choice(
      ...BINARY_LEVELS.map(([precedence, operators]) => prec.left(precedence, seq(
        field('left', $._expression),
        field('operator', operators.length === 1 ? operators[0] : choice(...operators)),
        field('right', $._expression),
      ))),
    ),

    cast_expression: $ => prec.left(PREC.CAST, seq(
      field('value', $._expression),
      'as',
      field('type', $._type),
    )),

    unary_expression: $ => prec(PREC.UNARY, seq(
      choice('-', '!', '~', '*', '&', seq('&', 'mut'), seq('&', 'raw', 'mut')),
      field('value', $._expression),
    )),

    try_expression: $ => prec(PREC.UNARY, seq(
      'try',
      field('value', $._expression),
    )),

    call_expression: $ => prec(PREC.CALL, seq(
      field('function', choice($._expression, $.generic_function)),
      field('arguments', $.arguments),
      optional($.trailing_block_argument),
    )),

    generic_function: $ => prec(PREC.POSTFIX, seq(
      field('name', $.module_path),
      field('arguments', $.generic_arguments),
    )),

    arguments: $ => seq(
      '(',
      commaSep($._expression),
      optional(','),
      ')',
    ),

    trailing_block_argument: $ => seq(
      optional('move'),
      '{',
      optional(seq(commaSep1($.identifier), '=>')),
      blockBody($),
      '}',
    ),

    index_expression: $ => prec(PREC.POSTFIX, seq(
      field('value', $._expression),
      '[',
      optional($._expression),
      optional(seq(':', optional($._expression))),
      ']',
    )),

    field_expression: $ => prec(PREC.POSTFIX, seq(
      field('value', $._expression),
      '.',
      field('name', choice($.identifier, $.tuple_index)),
    )),

    tuple_index: _ => /[0-9]+/,

    struct_expression: $ => prec(PREC.POSTFIX, seq(
      field('name', $.module_path),
      '{',
      commaSep($.field_initializer),
      optional(','),
      '}',
    )),

    field_initializer: $ => seq(
      field('name', $.identifier),
      optional(seq(':', field('value', $._expression))),
    ),

    self_expression: _ => 'self',

    parenthesized_expression: $ => seq(
      '(',
      $._expression,
      ')',
    ),

    tuple_expression: $ => seq(
      '(',
      $._expression,
      repeat1(seq(',', $._expression)),
      optional(','),
      ')',
    ),

    array_expression: $ => seq(
      '[',
      choice(
        seq($._expression, ';', $._expression),
        seq(commaSep($._expression), optional(',')),
      ),
      ']',
    ),

    unsafe_block: $ => seq(
      'unsafe',
      field('body', $.block),
    ),

    if_expression: $ => prec.right(seq(
      'if',
      optional(seq('let', field('pattern', $._pattern), '=')),
      field('condition', $._expression),
      field('consequence', $.block),
      optional(seq('else', choice($.block, $.if_expression))),
    )),

    match_expression: $ => seq(
      'match',
      field('value', $._expression),
      '{',
      repeat($.match_arm),
      '}',
    ),

    match_arm: $ => seq(
      field('pattern', $._pattern),
      optional(seq('if', field('guard', $._expression))),
      '=>',
      field('value', $._expression),
      optional(','),
    ),

    while_expression: $ => seq(
      'while',
      optional(seq('let', field('pattern', $._pattern), '=')),
      field('condition', $._expression),
      field('body', $.block),
    ),

    loop_expression: $ => seq(
      'loop',
      field('body', $.block),
    ),

    for_expression: $ => seq(
      'for',
      field('pattern', $._pattern),
      'in',
      field('value', $._expression),
      field('body', $.block),
    ),

    labeled_expression: $ => seq(
      field('label', $.label),
      ':',
      choice($.while_expression, $.loop_expression, $.for_expression),
    ),

    return_expression: $ => prec.right(seq(
      'return',
      optional($._expression),
    )),

    break_expression: $ => prec.right(seq(
      'break',
      optional($.label),
      optional($._expression),
    )),

    continue_expression: $ => prec.right(seq(
      'continue',
      optional($.label),
    )),

    label: _ => /'[A-Za-z_][A-Za-z0-9_]*/,

    // ---------------------------------------------------------------------
    // Literals and comments

    _literal: $ => choice(
      $.integer_literal,
      $.float_literal,
      $.string_literal,
      $.c_string_literal,
      $.char_literal,
      $.boolean_literal,
      $.null_literal,
    ),

    integer_literal: _ => token(seq(
      choice(
        /[0-9][0-9_]*/,
        /0[xX][0-9a-fA-F_]+/,
        /0[bB][01_]+/,
        /0[oO][0-7_]+/,
      ),
      optional(choice(
        'i8', 'i16', 'i32', 'i64', 'isize',
        'u8', 'u16', 'u32', 'u64', 'usize',
      )),
    )),

    float_literal: _ => token(seq(
      choice(
        seq(/[0-9][0-9_]*/, '.', /[0-9][0-9_]*/, optional(/[eE][+-]?[0-9][0-9_]*/)),
        seq(/[0-9][0-9_]*/, /[eE][+-]?[0-9][0-9_]*/),
        seq(/[0-9][0-9_]*/, choice('f32', 'f64')),
      ),
      optional(choice('f32', 'f64')),
    )),

    string_literal: _ => token(/"([^"\\\n]|\\.)*"/),

    c_string_literal: _ => token(/c"([^"\\\n]|\\.)*"/),

    char_literal: _ => token(/'(\\u\{[0-9a-fA-F]+\}|\\.|[^'\\\n])'/),

    boolean_literal: _ => choice('true', 'false'),

    null_literal: _ => 'null',

    identifier: _ => /[A-Za-z_][A-Za-z0-9_]*/,

    line_comment: _ => token(/\/\/[^\n]*/),

    block_comment: _ => token(/\/\*([^*]|\*+[^*/])*\*+\//),
  },
});
