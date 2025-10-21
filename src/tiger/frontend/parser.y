 /* TODO: Is this version appropriate? */
%require "3.8.2"
%language "c++"

 /* Generate parser.hh and location.hh */
%header

%define api.token.raw

/**
 * Request that symbols be handled as a whole (type, value, and possibly
 * location) in the scanner.
 */
%define api.token.constructor
/**
 * Use std::variant (type-safe union) to record semantic values.
 */
%define api.value.type variant

%code requires {
  #include "tiger/symbol/symbol.h"
  #include "tiger/absyn/absyn.h"
  class TigerFrontendDriver;
}

%param { TigerFrontendDriver& drv }
%locations

/* define YYDEBUG, so the symbol name can be read */
%define parse.trace

%code {
#include "tiger/frontend/driver.h"
#define GET_POS(loc) (loc)
}

 /* semantic values */

 /* terminals */
%token <sym::Symbol*> ID
%token <std::string> STRING
%token <int> INT

%token
  COMMA
  COLON
  LPAREN
  RPAREN
  LBRACK
  RBRACK
  LBRACE
  RBRACE
  DOT

%token
  ARRAY
  IF
  THEN
  WHILE
  FOR
  TO
  LET
  IN
  END
  BREAK
  NIL
  VAR

%left SEMICOLON
%nonassoc DO
%nonassoc LOWER
%nonassoc TYPE
%nonassoc FUNCTION
%nonassoc OF
%nonassoc LOW
%nonassoc ELSE
%right ASSIGN

%left OR
%left AND

%nonassoc EQ
%nonassoc NEQ
%nonassoc GT
%nonassoc LT
%nonassoc GE
%nonassoc LE

%left PLUS MINUS

%left TIMES DIVIDE

%left UMINUS

%left LBRACK RBRACK DOT

 /* nonterminals */
%nterm <absyn::Exp*> exp expseq
%nterm <absyn::ExpList*> actuals nonemptyactuals sequencing sequencing_exps
%nterm <absyn::Var*> lvalue /*one oneormore*/
%nterm <absyn::DecList*> decs decs_nonempty
%nterm <absyn::Dec*> decs_nonempty_s vardec
%nterm <absyn::EFieldList*> rec rec_nonempty
%nterm <absyn::EField*> rec_one
%nterm <absyn::NameAndTyList*> tydec
%nterm <absyn::NameAndTy*> tydec_one
%nterm <absyn::FieldList*> tyfields tyfields_nonempty
%nterm <absyn::Field*> tyfield
%nterm <absyn::Ty*> ty
%nterm <absyn::FunDecList*> fundec
%nterm <absyn::FunDec*> fundec_one
%nterm <absyn::AbsynTree*> program

%start program


 /* TODO: write more derivations here (lab3). */

%%
program: exp { drv.parse_result = new absyn::AbsynTree($1); }

exp: NIL  { $$ = new absyn::NilExp(@$); }
   | lvalue { $$ = new absyn::VarExp(@$, $1); }
   | INT { $$ = new absyn::IntExp(@$, $1); }
   | STRING { $$ = new absyn::StringExp(@$, $1); }
   | ID LPAREN actuals RPAREN { $$ = new absyn::CallExp(@$, $1, $3); }
   | MINUS exp %prec UMINUS { $$ = new absyn::OpExp(@$, absyn::MINUS_OP, new absyn::IntExp(@$, 0), $2); }
   | exp PLUS exp { $$ = new absyn::OpExp(@$, absyn::PLUS_OP, $1, $3); }
   | exp MINUS exp { $$ = new absyn::OpExp(@$, absyn::MINUS_OP, $1, $3); }
   | exp TIMES exp { $$ = new absyn::OpExp(@$, absyn::TIMES_OP, $1, $3); }
   | exp DIVIDE exp { $$ = new absyn::OpExp(@$, absyn::DIVIDE_OP, $1, $3); }
   | exp EQ exp { $$ = new absyn::OpExp(@$, absyn::EQ_OP, $1, $3); }
   | exp NEQ exp { $$ = new absyn::OpExp(@$, absyn::NEQ_OP, $1, $3); }
   | exp LT exp { $$ = new absyn::OpExp(@$, absyn::LT_OP, $1, $3); }
   | exp LE exp { $$ = new absyn::OpExp(@$, absyn::LE_OP, $1, $3); }
   | exp GT exp { $$ = new absyn::OpExp(@$, absyn::GT_OP, $1, $3); }
   | exp GE exp { $$ = new absyn::OpExp(@$, absyn::GE_OP, $1, $3); }
   | exp AND exp { $$ = new absyn::OpExp(@$, absyn::AND_OP, $1, $3); }
   | exp OR exp { $$ = new absyn::OpExp(@$, absyn::OR_OP, $1, $3); }
   | ID LBRACE rec RBRACE { $$ = new absyn::RecordExp(@$, $1, $3); }
   | ID LBRACK exp RBRACK OF exp { $$ = new absyn::ArrayExp(@$, $1, $3, $6); }
   | sequencing { $$ = new absyn::SeqExp(@$, $1); }
   | LPAREN exp RPAREN { $$ = $2; }
   | LPAREN RPAREN { $$ = new absyn::VoidExp(@$); }
   | lvalue ASSIGN exp { $$ = new absyn::AssignExp(@$, $1, $3); }
   | IF exp THEN exp ELSE exp{ $$ = new absyn::IfExp(@$, $2, $4, $6); }
   | IF exp THEN exp { $$ = new absyn::IfExp(@$, $2, $4, NULL); }
   | WHILE exp DO exp { $$ = new absyn::WhileExp(@$, $2, $4); }
   | FOR ID ASSIGN exp TO exp DO exp { $$ = new absyn::ForExp(@$, $2, $4, $6, $8); }
   | BREAK { $$ = new absyn::BreakExp(@$); }
   | LET decs IN expseq END { $$ = new absyn::LetExp(@$, $2, $4); }
   | ARRAY OF ID ASSIGN exp { $$ = new absyn::ArrayExp(@$, $3, $5, NULL); }

expseq: { $$ = new absyn::VoidExp(@$); }
      | sequencing_exps { $$ = new absyn::SeqExp(@$, $1); }

actuals: { $$ = new absyn::ExpList(); }
       | nonemptyactuals { $$ = $1; }

nonemptyactuals: exp { $$ = new absyn::ExpList($1); }
               | exp COMMA nonemptyactuals { $$ = $3->Prepend($1); }

sequencing: LPAREN sequencing_exps RPAREN { $$ = $2; }

sequencing_exps: exp { $$ = new absyn::ExpList($1); }
               | exp SEMICOLON sequencing_exps { $$ = $3->Prepend($1); }

lvalue: ID { $$ = new absyn::SimpleVar(@$, $1); }
      | lvalue DOT ID { $$ = new absyn::FieldVar(@$, $1, $3); }
      | lvalue LBRACK exp RBRACK { $$ = new absyn::SubscriptVar(@$, $1, $3); }
      | ID LBRACK exp RBRACK { $$ = new absyn::SubscriptVar(@$, new absyn::SimpleVar(@$, $1), $3); } /* avoid reduce-reduce */

// one: lvalue {$$ = $1; }
//    | ID { $$ = new absyn::SimpleVar(@$, $1); }

// oneormore: one { $$ = $1; }
//           | oneormore DOT ID { $$ = new absyn::FieldVar(@$, $1, $3); }
//           | oneormore LBRACK exp RBRACK { $$ = new absyn::SubscriptVar(@$, $1, $3); }

decs: { $$ = new absyn::DecList(); }
    | decs_nonempty { $$ = $1; }


decs_nonempty: decs_nonempty_s { $$ = new absyn::DecList($1); }
             | decs_nonempty_s decs_nonempty { $$ = $2->Prepend($1); }

decs_nonempty_s: vardec { $$ = $1; }
               | tydec { $$ = new absyn::TypeDec(@$, $1); }
               | fundec { $$ = new absyn::FunctionDec(@$, $1); }

vardec: VAR ID ASSIGN exp { $$ = new absyn::VarDec(@$, $2, NULL, $4); }
      | VAR ID COLON ID ASSIGN exp { $$ = new absyn::VarDec(@$, $2, $4, $6); }

rec : { $$ = new absyn::EFieldList(); }
    | rec_nonempty { $$ = $1; }

rec_nonempty: rec_one { $$ = new absyn::EFieldList($1); }
            | rec_one COMMA rec_nonempty { $$ = $3->Prepend($1); }

rec_one: ID EQ exp { $$ = new absyn::EField($1, $3); }

tydec: tydec_one { $$ = new absyn::NameAndTyList($1); }
     | tydec_one tydec { $$ = $2->Prepend($1); }

tydec_one: TYPE ID EQ ty { $$ = new absyn::NameAndTy($2, $4); }

tyfields: { $$ = new absyn::FieldList(); }
         | tyfields_nonempty { $$ = $1; }

tyfields_nonempty: tyfield { $$ = new absyn::FieldList($1); }
                 | tyfield COMMA tyfields_nonempty { $$ = $3->Prepend($1); }

tyfield: ID COLON ID { $$ = new absyn::Field(@$, $1, $3); }

ty: ID { $$ = new absyn::NameTy(@$, $1); }
  | ARRAY OF ID { $$ = new absyn::ArrayTy(@$, $3); }
  | LBRACE tyfields RBRACE { $$ = new absyn::RecordTy(@$, $2); }

fundec: fundec_one { $$ = new absyn::FunDecList($1); }
      | fundec_one fundec { $$ = $2->Prepend($1); }

fundec_one: FUNCTION ID LPAREN tyfields RPAREN EQ exp { $$ = new absyn::FunDec(@$, $2, $4, NULL, $7); }
          | FUNCTION ID LPAREN tyfields RPAREN COLON ID EQ exp { $$ = new absyn::FunDec(@$, $2, $4, $7, $9); }
 /* End of TODO */

%%
 /* User-supplied error report interface */
void yy::parser::error (const location_type& l, const std::string& m)
{
  drv.errormsg.Error(l, m);
}
