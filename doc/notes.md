# Lab1

## File related
src/straightline/slp.{h,cc}

## Goal
Complete a intepreter of simple Tiger

- AST build
- brief semantic analysis(MaxArgs)
- simple backend: Table()

# Lab2

## File related
src/tiger/frontend/scanner.lex

## Goal
Lexical Analysis of frontend

- eat up string and output token

## Challenge

- nested comment and ""
- how to record token pos
- 控制字符转义：\^A 到 \^Z（ASCII 码转换 yytext[2] - '@'）
- 十进制转义：\ddd（1-3 位数字，需要调用 dec2char() 解析）
- 模式匹配顺序：长模式需优先匹配（如 \\^[A-Z] 需在 \\{dec} 之前）

## My doubt

- multiple \n
- low lower uminus not implemented

# Lab3

## File related
src/tiger/parser.y

## Goal
Syntax Analysis of frontend

- eat up tokens and output AST

## Challenge

- reading instruction of tiger
- mutually recursive
- conflicts
    - RR: lvalue : ID LBRACK exp RBRACK
    - SR: uminus: %left UMINUS
    - RR: if then else: %nonassoc ELSE

# Lab4

## File related
src/tiger/semant/semant.cc

## Goal
Semantic Analysis of frontend

- go through AST and type checking

## Challenge

- what to pass when error occurs: void if ok else int
- understand env system
- recursive defination: type dec, use itself as field type

# Lab5-1

## File related
src/tiger/escape/escape.cc

## Goal
Escape Analysis of middle

- if a var is escaped

## Challenge

- when escape was initialized: false

# Lab5-2

## File related
src/tiger/translate/translate.{cc, h}
src/tiger/frame/x64frame.cc

## Goal
Tiger LLVM IR

## Challenge

- how frame is managed: offset
- if: nested

