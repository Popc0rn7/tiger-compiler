/* -*- mode: c++; -*- */
%{

#include "parser.hh"
#include "tiger/frontend/driver.h"

static char string_buf[1024];
static char *string_buf_ptr;
static int comment_level = 0;

using location_type = yy::parser::location_type;
%}

 /* disable useless options so we don't need `-lfl` when compiling */
%option noyywrap nounput noinput batch

%{
  yy::parser::symbol_type make_ID(std::string_view, const location_type&);
  yy::parser::symbol_type make_INT(const std::string &, const location_type&);
  char dec2char(const char *dec);
%}

 /* You can add lex definitions here. */
digit [0-9]
id [a-zA-Z][0-9a-zA-Z_]*
dec [0-9]{1,3}
empty [ \t\n\r]+
 /* states */
%x COMMENT STR

%{
// Code run each time a pattern is matched.
#define YY_USER_ACTION  loc.columns(yyleng);
#define ERROR(message) throw yy::parser::syntax_error(loc, message)
%}

%%
%{
  // Code run each time yylex is called.
  // A handy shortcut to the location held by the driver.
  yy::location& loc = drv.location;
  // Set begin to end.
  loc.step();
%}

 /**
  * All token names that you might use:
  *   ID
  *   STRING
  *   INT
  *   COMMA
  *   COLON
  *   LPAREN
  *   RPAREN
  *   LBRACK
  *   RBRACK
  *   LBRACE
  *   RBRACE
  *   DOT
  *   ARRAY
  *   IF
  *   THEN
  *   WHILE
  *   FOR
  *   TO
  *   LET
  *   IN
  *   END
  *   BREAK
  *   NIL
  *   VAR
  *   SEMICOLON
  *   DO
  *   LOWER
  *   TYPE
  *   FUNCTION
  *   OF
  *   LOW
  *   ELSE
  *   ASSIGN
  *   OR
  *   AND
  *   EQ
  *   NEQ
  *   GT
  *   LT
  *   GE
  *   LE
  *   PLUS
  *   MINUS
  *   TIMES
  *   DIVIDE
  *   UMINUS
  */

 /* TODO: add your rules here (lab2). */

"\"" {
  BEGIN(STR);
  string_buf_ptr = string_buf;
}
"/"+"*" { comment_level = 1; BEGIN(COMMENT); }

<STR>{
  "\"" {
    *string_buf_ptr = '\0';
    BEGIN(INITIAL);
    return yy::parser::make_STRING(string_buf, loc);
  }
  "\\\"" *string_buf_ptr++ = '\"';
  "\\n" *string_buf_ptr++ = '\n';
  "\\t" *string_buf_ptr++ = '\t';
  "\\r" *string_buf_ptr++ = '\r';
  "\\\\" *string_buf_ptr++ = '\\';
  "\\^"[A-Z] *string_buf_ptr++ = yytext[2] - '@'; // control characters
  "\\"{empty}"\\" /* skip escaped newline */ {loc.lines(1);}
  "\\"{dec} *string_buf_ptr++ = dec2char(yytext + 1);
  . {
    *string_buf_ptr++ = yytext[0];
  }
}

<COMMENT>{
  "/*" { comment_level++; }
  "*/" { comment_level--; loc.step(); if (comment_level == 0) BEGIN(INITIAL); }
  .    { loc.step(); }
  "\n" { loc.lines(1); }
}



 /* reserved words */
"array"     return yy::parser::make_ARRAY(loc);
"if"        return yy::parser::make_IF(loc);
"then"      return yy::parser::make_THEN(loc);
"while"     return yy::parser::make_WHILE(loc);
"for"       return yy::parser::make_FOR(loc);
"to"        return yy::parser::make_TO(loc);
"let"       return yy::parser::make_LET(loc);
"in"        return yy::parser::make_IN(loc);
"end"       return yy::parser::make_END(loc);
"break"     return yy::parser::make_BREAK(loc);
"nil"       return yy::parser::make_NIL(loc);
"var"       return yy::parser::make_VAR(loc);

"do"        return yy::parser::make_DO(loc);
"type"      return yy::parser::make_TYPE(loc);
"function"  return yy::parser::make_FUNCTION(loc);
"of"        return yy::parser::make_OF(loc);
"else"      return yy::parser::make_ELSE(loc);

 /*
  * skip white space chars.
  * space, tabs and LF
  */
[ \t]+ { loc.step(); }
\n+ { loc.lines(yyleng); loc.step(); }

":="    return yy::parser::make_ASSIGN(loc);
","     return yy::parser::make_COMMA(loc);
":"     return yy::parser::make_COLON(loc);
"("     return yy::parser::make_LPAREN(loc);
")"     return yy::parser::make_RPAREN(loc);
"["     return yy::parser::make_LBRACK(loc);
"]"     return yy::parser::make_RBRACK(loc);
"{"     return yy::parser::make_LBRACE(loc);
"}"     return yy::parser::make_RBRACE(loc);
"."     return yy::parser::make_DOT(loc);

";"     return yy::parser::make_SEMICOLON(loc);
"|"     return yy::parser::make_OR(loc);
"&"     return yy::parser::make_AND(loc);
"="     return yy::parser::make_EQ(loc);
"<>"    return yy::parser::make_NEQ(loc);
">"     return yy::parser::make_GT(loc);
"<"     return yy::parser::make_LT(loc);
">="    return yy::parser::make_GE(loc);
"<="    return yy::parser::make_LE(loc);

"+"     return yy::parser::make_PLUS(loc);
"-"     return yy::parser::make_MINUS(loc);
"*"     return yy::parser::make_TIMES(loc);
"/"     return yy::parser::make_DIVIDE(loc);

{id}    return make_ID(yytext, loc);
{digit}+ return make_INT(yytext, loc);

 /* TODO: low, lower, uminus */

. { ERROR("illegal token"); }

 /* End of TODO */

%%

yy::parser::symbol_type make_ID(std::string_view s, const location_type &loc) {
  return yy::parser::make_ID(sym::Symbol::UniqueSymbol(s), loc);
}

yy::parser::symbol_type make_INT(const std::string &s, const location_type &loc)
{
  try {
    int n = std::stoi(s);
    return yy::parser::make_INT(n, loc);
  } catch (std::out_of_range const& ex) {
    ERROR("integer is out of range: " + s);
  }
}

yy::parser::symbol_type make_STRING(const std::string &s, const location_type &loc)
{
  std::string str = s.substr(0, s.length() - 1); // remove the last "
  for (size_t i = 0; i < str.length(); ++i) {
    if (str[i] == '\\') {
      if (i + 1 >= str.length()) {
        ERROR("invalid string literal");
      }
      char next_char = str[i + 1];
      switch (next_char) {
        case 'n': str[i] = '\n'; break;
        case 't': str[i] = '\t'; break;
        case 'r': str[i] = '\r'; break;
        case '\\': str[i] = '\\'; break;
        case '"': str[i] = '"'; break;
        default:
          ERROR("invalid escape sequence: \\" + std::string(1, next_char));
      }
      str.erase(i + 1, 1); // remove the escape character
    }
  }
  return yy::parser::make_STRING(str, loc);
}

void TigerFrontendDriver::scan_begin() {
  if (file->empty() || *file == "-") {
    yyin = stdin;
  } else if (!(yyin = fopen(file->c_str(), "r"))) {
    std::cerr << "cannot open " << *file << ": " << strerror(errno) << std::endl;
    exit(EXIT_FAILURE);
  }
  location.initialize(file);
}

void TigerFrontendDriver::scan_end() {
  fclose(yyin);
}

char dec2char(const char *dec) {
  int val = (dec[0] - '0') * 100 + (dec[1] - '0') * 10 + (dec[2] - '0');
  return static_cast<char>(val);
}