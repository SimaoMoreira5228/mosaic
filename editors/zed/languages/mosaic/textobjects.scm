(function_item) @function.around
(function_item
  body: (block) @function.inside)
(struct_item) @class.around
(enum_item) @class.around
(interface_item) @class.around
(extend_item) @class.around
(line_comment)+ @comment.around
