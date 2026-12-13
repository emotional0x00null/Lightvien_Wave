/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef LIGHTOS_FIRELIGHT_H
#define LIGHTOS_FIRELIGHT_H
/*
 * lang/firelight.h — LightOS'un built-in dili: FireLight
 * ============================================================================
 * KAPSAM (v1, dürüstçe sınırlı): değişkenler, sayı/metin ifadeleri,
 * +,-,*,/,% (mod, tam sayı), karşılaştırmalar, and/or/not, if/else/end,
 * while/end, print, ve sadece "#type GUI" dosyalarında: title/clear/rect/
 * pixel/text çizim komutları.
 * Fonksiyon TANIMLAMA (kullanıcı fonksiyonları) v1'de YOK — bu bilinçli bir
 * kapsam sınırı, sonraki adım olarak eklenebilir.
 *
 * Bu dosya işletim sistemine özgü HİÇBİR ŞEY kullanmaz (VFS/GUI/syscall yok)
 * — tamamen taşınabilir, sabit boyutlu dizilerle çalışan bir lexer+parser+
 * tree-walking interpreter'dır (kernel'de genel bir heap/malloc olmadığı için
 * tıpkı projenin geri kalanı gibi 'new'/'malloc' KULLANMAZ). Bu sayede önce
 * burada, host makinede (gerçek derleyici + gerçek çalıştırma ile) test
 * edilebiliyor, sonra aynı kodu kernel GUI/terminal katmanı çağırıyor.
 *
 * .usra dosya formatı:
 *   1. satır: "#type GUI" veya "#type Terminal"  (zorunlu)
 *   gerisi: FireLight kaynak kodu
 *
 * Dil örneği:
 *   #type Terminal
 *   let i = 0
 *   while i < 5
 *       print "tick " + i
 *       let i = i + 1
 *   end
 *
 *   #type GUI
 *   title "Demo"
 *   clear "202020"
 *   rect 10 10 100 40 "3060C0"
 *   text 20 25 "Merhaba FireLight" "FFFFFF"
 *
 * NOT: renkler TIRNAKLI hex string olarak yazılır ("RRGGBB"). Tırnaksız bir
 * hex kod (örn. 3060C0) lexer'da NUMBER(3060) + IDENT(C0) diye iki ayrı
 * token'a bölünür ve parse hatası verir — bu kısıtlama bilinçlidir, ayrı
 * bir hex-literal söz dizimi eklemek yerine var olan string tipini
 * kullanmayı tercih ettik.
 */
#include <stdint.h>

namespace firelight {

/* ── Değer: sayı ya da metin (dinamik tipli, tek tip) ── */
struct Value {
    bool   is_str;
    double num;
    char   str[64];
    Value():is_str(false),num(0){ str[0]=0; }
    static Value Num(double n){ Value v; v.is_str=false; v.num=n; return v; }
    static Value Str(const char* s){
        Value v; v.is_str=true; v.num=0;
        int i=0; while(s[i]&&i<63){ v.str[i]=s[i]; i++; } v.str[i]=0;
        return v;
    }
};

/* ── Küçük string yardımcıları (projede std yok) ── */
static int fl_strlen(const char* s){ int n=0; while(s[n]) n++; return n; }
static void fl_strcpy(char* d,const char* s,int cap){
    int i=0; while(s[i]&&i<cap-1){ d[i]=s[i]; i++; } d[i]=0;
}
static bool fl_streq(const char* a,const char* b){
    int i=0; while(a[i]&&b[i]){ if(a[i]!=b[i]) return false; i++; }
    return a[i]==b[i];
}
static void fl_append(char* d,int& p,int cap,const char* s){
    int i=0; while(s[i]&&p<cap-1){ d[p++]=s[i]; i++; }
    d[p]=0;
}
static void fl_append_num(char* d,int& p,int cap,double n){
    long whole=(long)n;
    double frac=n-(double)whole;
    if(frac<0) frac=-frac;
    char tmp[32]; int ti=0;
    bool neg=whole<0; unsigned long uw=neg?(unsigned long)(-whole):(unsigned long)whole;
    if(uw==0) tmp[ti++]='0';
    while(uw>0){ tmp[ti++]='0'+(int)(uw%10); uw/=10; }
    if(neg && p<cap-1) d[p++]='-';
    for(int k=ti-1;k>=0&&p<cap-1;k--) d[p++]=tmp[k];
    /* basit ondalık: değer tam sayı değilse 2 basamak göster */
    if(frac>0.0001 && p<cap-3){
        d[p++]='.';
        int cents=(int)(frac*100+0.5);
        d[p++]='0'+(cents/10)%10;
        d[p++]='0'+cents%10;
    }
    d[p]=0;
}

/* ── Lexer ── */
enum TokType {
    T_EOF, T_NUM, T_STR, T_IDENT,
    T_LET, T_PRINT, T_IF, T_ELSE, T_END, T_WHILE,
    T_AND, T_OR, T_NOT, T_TRUE, T_FALSE,
    T_TITLE, T_CLEAR, T_RECT, T_PIXEL, T_TEXT, /* yalnızca GUI script'lerinde anlamlı */
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PERCENT,
    T_EQ, T_EQEQ, T_NEQ, T_LT, T_GT, T_LE, T_GE,
    T_LPAREN, T_RPAREN,
    T_NEWLINE,
};

struct Token {
    TokType type;
    char    text[48];
    double  num;
};

static const int MAX_TOKENS = 1024;

struct Lexer {
    Token tokens[MAX_TOKENS];
    int   count;
    bool  error;
    char  error_msg[64];

    void Reset(){ count=0; error=false; error_msg[0]=0; }

    void Push(TokType t,const char* txt="",double n=0){
        if(count>=MAX_TOKENS){ error=true; fl_strcpy(error_msg,"too many tokens",64); return; }
        tokens[count].type=t;
        fl_strcpy(tokens[count].text,txt,48);
        tokens[count].num=n;
        count++;
    }

    static TokType KeywordOf(const char* w){
        if(fl_streq(w,"let"))   return T_LET;
        if(fl_streq(w,"print")) return T_PRINT;
        if(fl_streq(w,"if"))    return T_IF;
        if(fl_streq(w,"else"))  return T_ELSE;
        if(fl_streq(w,"end"))   return T_END;
        if(fl_streq(w,"while")) return T_WHILE;
        if(fl_streq(w,"and"))   return T_AND;
        if(fl_streq(w,"or"))    return T_OR;
        if(fl_streq(w,"not"))   return T_NOT;
        if(fl_streq(w,"true"))  return T_TRUE;
        if(fl_streq(w,"false")) return T_FALSE;
        if(fl_streq(w,"title")) return T_TITLE;
        if(fl_streq(w,"clear")) return T_CLEAR;
        if(fl_streq(w,"rect"))  return T_RECT;
        if(fl_streq(w,"pixel")) return T_PIXEL;
        if(fl_streq(w,"text"))  return T_TEXT;
        return T_IDENT;
    }

    void Lex(const char* src){
        Reset();
        int i=0;
        while(src[i]){
            char c=src[i];
            if(c=='\n'){ Push(T_NEWLINE); i++; continue; }
            if(c==' '||c=='\t'||c=='\r'){ i++; continue; }
            if(c=='/'&&src[i+1]=='/'){ while(src[i]&&src[i]!='\n') i++; continue; }
            if(c>='0'&&c<='9'){
                double v=0; while(src[i]>='0'&&src[i]<='9'){ v=v*10+(src[i]-'0'); i++; }
                if(src[i]=='.'&&src[i+1]>='0'&&src[i+1]<='9'){
                    i++; double frac=0,scale=0.1;
                    while(src[i]>='0'&&src[i]<='9'){ frac+=(src[i]-'0')*scale; scale*=0.1; i++; }
                    v+=frac;
                }
                Push(T_NUM,"",v);
                continue;
            }
            if(c=='"'){
                i++; char buf[64]; int bi=0;
                while(src[i]&&src[i]!='"'&&bi<63){ buf[bi++]=src[i]; i++; }
                buf[bi]=0;
                if(src[i]=='"') i++;
                else { error=true; fl_strcpy(error_msg,"unterminated string",64); return; }
                Push(T_STR,buf);
                continue;
            }
            if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'){
                char buf[48]; int bi=0;
                while(((src[i]>='a'&&src[i]<='z')||(src[i]>='A'&&src[i]<='Z')||
                       (src[i]>='0'&&src[i]<='9')||src[i]=='_') && bi<47){ buf[bi++]=src[i]; i++; }
                buf[bi]=0;
                TokType kw=KeywordOf(buf);
                Push(kw, kw==T_IDENT?buf:"");
                continue;
            }
            if(c=='='&&src[i+1]=='='){ Push(T_EQEQ); i+=2; continue; }
            if(c=='!'&&src[i+1]=='='){ Push(T_NEQ);  i+=2; continue; }
            if(c=='<'&&src[i+1]=='='){ Push(T_LE);   i+=2; continue; }
            if(c=='>'&&src[i+1]=='='){ Push(T_GE);   i+=2; continue; }
            switch(c){
                case '+': Push(T_PLUS);  i++; continue;
                case '-': Push(T_MINUS); i++; continue;
                case '*': Push(T_STAR);  i++; continue;
                case '/': Push(T_SLASH); i++; continue;
                case '%': Push(T_PERCENT); i++; continue;
                case '=': Push(T_EQ);    i++; continue;
                case '<': Push(T_LT);    i++; continue;
                case '>': Push(T_GT);    i++; continue;
                case '(': Push(T_LPAREN);i++; continue;
                case ')': Push(T_RPAREN);i++; continue;
                default:
                    error=true; fl_strcpy(error_msg,"unexpected character",64);
                    return;
            }
        }
        Push(T_EOF);
    }
};

/* ── Expression AST (düz dizi, pointer yok) ── */
enum ExprType { E_NUM, E_STR, E_VAR, E_BIN, E_UN };
enum BinOp { OP_ADD,OP_SUB,OP_MUL,OP_DIV,OP_MOD,OP_EQ,OP_NEQ,OP_LT,OP_GT,OP_LE,OP_GE,OP_AND,OP_OR };
enum UnOp  { OP_NEG,OP_NOT };

struct Expr {
    ExprType type;
    double   num;
    char     str[64];
    char     var[48];
    BinOp    bop;
    UnOp     uop;
    int      lhs,rhs; /* exprs[] içindeki indeksler, -1 = yok */
};

/* ── Statement AST (düz dizi; if/while gövdesi [body_start,body_end) aralığı) ── */
enum StmtType { S_LET, S_PRINT, S_IF, S_WHILE, S_TITLE, S_CLEAR, S_RECT, S_PIXEL, S_TEXT };

struct Stmt {
    StmtType type;
    char     var[48];     /* S_LET için hedef değişken */
    int      expr;        /* ana ifade (let değeri / print değeri / if-while koşulu) */
    int      extra_expr[4]; /* rect/pixel/text gibi çok argümanlı komutlar için (x,y,w,h ya da x,y,renk vs.) */
    int      then_start,then_end; /* [then_start,then_end) = if/while gövdesi */
    int      else_start,else_end; /* [else_start,else_end) = else gövdesi (yoksa boş aralık) */
};

static const int MAX_EXPRS = 1024;
static const int MAX_STMTS = 512;
static const int MAX_VARS  = 64;

struct Program {
    Expr exprs[MAX_EXPRS]; int expr_count;
    Stmt stmts[MAX_STMTS]; int stmt_count;
    bool is_gui;           /* #type GUI mi Terminal mi */
    bool error;
    char error_msg[96];

    void Reset(bool gui){
        expr_count=0; stmt_count=0; is_gui=gui; error=false; error_msg[0]=0;
    }
    int NewExpr(){
        if(expr_count>=MAX_EXPRS){ error=true; fl_strcpy(error_msg,"program too large (expressions)",96); return -1; }
        exprs[expr_count].lhs=-1; exprs[expr_count].rhs=-1; exprs[expr_count].str[0]=0; exprs[expr_count].var[0]=0;
        return expr_count++;
    }
    int NewStmt(){
        if(stmt_count>=MAX_STMTS){ error=true; fl_strcpy(error_msg,"program too large (statements)",96); return -1; }
        Stmt& s=stmts[stmt_count];
        s.var[0]=0; s.expr=-1;
        s.extra_expr[0]=s.extra_expr[1]=s.extra_expr[2]=s.extra_expr[3]=-1;
        s.then_start=s.then_end=s.else_start=s.else_end=0;
        return stmt_count++;
    }
};

/* ── Parser (recursive descent, precedence climbing) ── */
struct Parser {
    Lexer*   lex;
    Program* prog;
    int      pos;

    Token& Cur(){ return lex->tokens[pos]; }
    bool   Check(TokType t){ return Cur().type==t; }
    void   SkipNewlines(){ while(Check(T_NEWLINE)) pos++; }
    bool   Match(TokType t){ if(Check(t)){ pos++; return true; } return false; }
    void   Fail(const char* msg){
        if(!prog->error){ prog->error=true; fl_strcpy(prog->error_msg,msg,96); }
    }
    bool   Expect(TokType t,const char* msg){
        if(Match(t)) return true;
        Fail(msg); return false;
    }

    /* primary := NUM | STR | TRUE | FALSE | IDENT | '(' expr ')' | '-' unary | 'not' unary */
    int ParsePrimary(){
        if(prog->error) return -1;
        if(Check(T_NUM)){ int e=prog->NewExpr(); if(e<0)return -1; prog->exprs[e].type=E_NUM; prog->exprs[e].num=Cur().num; pos++; return e; }
        if(Check(T_STR)){ int e=prog->NewExpr(); if(e<0)return -1; prog->exprs[e].type=E_STR; fl_strcpy(prog->exprs[e].str,Cur().text,64); pos++; return e; }
        if(Check(T_TRUE)){ int e=prog->NewExpr(); if(e<0)return -1; prog->exprs[e].type=E_NUM; prog->exprs[e].num=1; pos++; return e; }
        if(Check(T_FALSE)){ int e=prog->NewExpr(); if(e<0)return -1; prog->exprs[e].type=E_NUM; prog->exprs[e].num=0; pos++; return e; }
        if(Check(T_IDENT)){ int e=prog->NewExpr(); if(e<0)return -1; prog->exprs[e].type=E_VAR; fl_strcpy(prog->exprs[e].var,Cur().text,48); pos++; return e; }
        if(Match(T_LPAREN)){ int e=ParseExpr(); Expect(T_RPAREN,"expected ')'"); return e; }
        if(Match(T_MINUS)){ int e=prog->NewExpr(); if(e<0)return -1; prog->exprs[e].type=E_UN; prog->exprs[e].uop=OP_NEG; prog->exprs[e].lhs=ParsePrimary(); return e; }
        if(Match(T_NOT)){ int e=prog->NewExpr(); if(e<0)return -1; prog->exprs[e].type=E_UN; prog->exprs[e].uop=OP_NOT; prog->exprs[e].lhs=ParsePrimary(); return e; }
        Fail("expected an expression");
        return -1;
    }
    int ParseMul(){
        int l=ParsePrimary();
        while(Check(T_STAR)||Check(T_SLASH)||Check(T_PERCENT)){
            BinOp op=Check(T_STAR)?OP_MUL:(Check(T_SLASH)?OP_DIV:OP_MOD); pos++;
            int r=ParsePrimary();
            int e=prog->NewExpr(); if(e<0)return -1;
            prog->exprs[e].type=E_BIN; prog->exprs[e].bop=op; prog->exprs[e].lhs=l; prog->exprs[e].rhs=r; l=e;
        }
        return l;
    }
    int ParseAdd(){
        int l=ParseMul();
        while(Check(T_PLUS)||Check(T_MINUS)){
            BinOp op=Check(T_PLUS)?OP_ADD:OP_SUB; pos++;
            int r=ParseMul();
            int e=prog->NewExpr(); if(e<0)return -1;
            prog->exprs[e].type=E_BIN; prog->exprs[e].bop=op; prog->exprs[e].lhs=l; prog->exprs[e].rhs=r; l=e;
        }
        return l;
    }
    int ParseCompare(){
        int l=ParseAdd();
        while(Check(T_EQEQ)||Check(T_NEQ)||Check(T_LT)||Check(T_GT)||Check(T_LE)||Check(T_GE)){
            BinOp op = Check(T_EQEQ)?OP_EQ : Check(T_NEQ)?OP_NEQ : Check(T_LT)?OP_LT :
                       Check(T_GT)?OP_GT  : Check(T_LE)?OP_LE  : OP_GE;
            pos++;
            int r=ParseAdd();
            int e=prog->NewExpr(); if(e<0)return -1;
            prog->exprs[e].type=E_BIN; prog->exprs[e].bop=op; prog->exprs[e].lhs=l; prog->exprs[e].rhs=r; l=e;
        }
        return l;
    }
    int ParseAnd(){
        int l=ParseCompare();
        while(Match(T_AND)){
            int r=ParseCompare();
            int e=prog->NewExpr(); if(e<0)return -1;
            prog->exprs[e].type=E_BIN; prog->exprs[e].bop=OP_AND; prog->exprs[e].lhs=l; prog->exprs[e].rhs=r; l=e;
        }
        return l;
    }
    int ParseExpr(){
        int l=ParseAnd();
        while(Match(T_OR)){
            int r=ParseAnd();
            int e=prog->NewExpr(); if(e<0)return -1;
            prog->exprs[e].type=E_BIN; prog->exprs[e].bop=OP_OR; prog->exprs[e].lhs=l; prog->exprs[e].rhs=r; l=e;
        }
        return l;
    }

    /* block := { statement NEWLINE } , biter: 'else'/'end'/EOF görülünce (tüketmeden) */
    void ParseBlock(int& start,int& end){
        SkipNewlines();
        start=prog->stmt_count;
        while(!Check(T_ELSE)&&!Check(T_END)&&!Check(T_EOF)&&!prog->error){
            ParseStatement();
            SkipNewlines();
        }
        end=prog->stmt_count;
    }

    void ParseStatement(){
        if(prog->error) return;
        if(Match(T_LET)){
            if(!Check(T_IDENT)){ Fail("expected variable name after 'let'"); return; }
            int si=prog->NewStmt(); if(si<0) return;
            fl_strcpy(prog->stmts[si].var,Cur().text,48); pos++;
            if(!Expect(T_EQ,"expected '=' in let")) return;
            prog->stmts[si].type=S_LET;
            prog->stmts[si].expr=ParseExpr();
            return;
        }
        if(Match(T_PRINT)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_PRINT;
            prog->stmts[si].expr=ParseExpr();
            return;
        }
        if(Match(T_IF)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_IF;
            prog->stmts[si].expr=ParseExpr();
            ParseBlock(prog->stmts[si].then_start,prog->stmts[si].then_end);
            if(Match(T_ELSE)) ParseBlock(prog->stmts[si].else_start,prog->stmts[si].else_end);
            else { prog->stmts[si].else_start=prog->stmts[si].then_end; prog->stmts[si].else_end=prog->stmts[si].then_end; }
            Expect(T_END,"expected 'end' to close 'if'");
            return;
        }
        if(Match(T_WHILE)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_WHILE;
            prog->stmts[si].expr=ParseExpr();
            ParseBlock(prog->stmts[si].then_start,prog->stmts[si].then_end);
            Expect(T_END,"expected 'end' to close 'while'");
            return;
        }
        if(!prog->is_gui && (Check(T_TITLE)||Check(T_CLEAR)||Check(T_RECT)||Check(T_PIXEL)||Check(T_TEXT))){
            Fail("drawing commands (title/clear/rect/pixel/text) require '#type GUI'");
            return;
        }
        if(Match(T_TITLE)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_TITLE; prog->stmts[si].expr=ParseExpr();
            return;
        }
        if(Match(T_CLEAR)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_CLEAR; prog->stmts[si].extra_expr[0]=ParseExpr();
            return;
        }
        if(Match(T_RECT)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_RECT;
            for(int k=0;k<4;k++) prog->stmts[si].extra_expr[k]=ParseExpr();
            prog->stmts[si].expr=ParseExpr(); /* renk */
            return;
        }
        if(Match(T_PIXEL)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_PIXEL;
            prog->stmts[si].extra_expr[0]=ParseExpr();
            prog->stmts[si].extra_expr[1]=ParseExpr();
            prog->stmts[si].expr=ParseExpr(); /* renk */
            return;
        }
        if(Match(T_TEXT)){
            int si=prog->NewStmt(); if(si<0) return;
            prog->stmts[si].type=S_TEXT;
            prog->stmts[si].extra_expr[0]=ParseExpr();
            prog->stmts[si].extra_expr[1]=ParseExpr();
            prog->stmts[si].extra_expr[2]=ParseExpr(); /* metin (string expr) */
            prog->stmts[si].expr=ParseExpr();          /* renk */
            return;
        }
        Fail("unexpected statement");
    }

    void ParseProgram(){
        pos=0;
        SkipNewlines();
        while(!Check(T_EOF)&&!prog->error){
            ParseStatement();
            SkipNewlines();
        }
    }
};

/* ── Interpreter ── */
struct Var { char name[48]; Value value; bool used; };

/* GUI script'lerin "çiz" komutları, yan etki üretmeden host/kernel'e
 * aktarılabilsin diye bir komut listesine kaydedilir (bkz. dosya başı
 * yorumu: script bir kere çalışır, sonucu sabit bir tuval olarak kalır). */
enum DrawCmdType { D_CLEAR, D_RECT, D_PIXEL, D_TEXT };
struct DrawCmd {
    DrawCmdType type;
    int x,y,w,h;
    uint32_t color;
    char text[64];
};
static const int MAX_DRAW_CMDS = 256;

struct Interpreter {
    Program* prog;
    Var      vars[MAX_VARS];
    int      var_count;

    char     title[48];
    DrawCmd  draw_cmds[MAX_DRAW_CMDS];
    int      draw_count;

    bool     runtime_error;
    char     runtime_error_msg[96];
    int      steps;
    static const int MAX_STEPS = 200000; /* sonsuz döngüye karşı güvenlik sınırı */

    /* Terminal tipi script'lerde her 'print' burayı çağırır. GUI tipinde de
     * print, küçük bir konsol şeridine yazmak için aynı callback'i kullanır. */
    void (*on_print)(void* ctx,const char* line);
    void* print_ctx;

    void Init(Program* p, void (*printer)(void*,const char*), void* ctx){
        prog=p; var_count=0; draw_count=0; runtime_error=false; runtime_error_msg[0]=0;
        steps=0; on_print=printer; print_ctx=ctx;
        fl_strcpy(title,"FireLight",48);
    }

    Var* FindVar(const char* name){
        for(int i=0;i<var_count;i++) if(vars[i].used && fl_streq(vars[i].name,name)) return &vars[i];
        return nullptr;
    }
    void SetVar(const char* name, const Value& v){
        Var* existing=FindVar(name);
        if(existing){ existing->value=v; return; }
        if(var_count>=MAX_VARS){ Fail("too many variables"); return; }
        fl_strcpy(vars[var_count].name,name,48);
        vars[var_count].value=v;
        vars[var_count].used=true;
        var_count++;
    }

    void Fail(const char* msg){
        if(!runtime_error){ runtime_error=true; fl_strcpy(runtime_error_msg,msg,96); }
    }

    bool Truthy(const Value& v){ return v.is_str ? v.str[0]!=0 : v.num!=0; }

    void ValueToStr(const Value& v, char* out, int cap){
        if(v.is_str){ fl_strcpy(out,v.str,cap); return; }
        int p=0; fl_append_num(out,p,cap,v.num);
    }

    uint32_t ValueToColor(const Value& v){
        /* "RRGGBB" hex string ya da zaten sayısal bir renk kodu kabul eder */
        if(!v.is_str) return (uint32_t)(int64_t)v.num;
        uint32_t c=0;
        for(int i=0;v.str[i]&&i<6;i++){
            char ch=v.str[i]; uint32_t d;
            if(ch>='0'&&ch<='9') d=(uint32_t)(ch-'0');
            else if(ch>='a'&&ch<='f') d=(uint32_t)(ch-'a'+10);
            else if(ch>='A'&&ch<='F') d=(uint32_t)(ch-'A'+10);
            else return 0xFFFFFF;
            c=c*16+d;
        }
        return c;
    }

    Value Eval(int ei){
        if(runtime_error || ei<0) return Value::Num(0);
        if(++steps>MAX_STEPS){ Fail("step limit exceeded (infinite loop?)"); return Value::Num(0); }
        Expr& e=prog->exprs[ei];
        switch(e.type){
            case E_NUM: return Value::Num(e.num);
            case E_STR: return Value::Str(e.str);
            case E_VAR: {
                Var* v=FindVar(e.var);
                if(!v){ Fail("undefined variable"); return Value::Num(0); }
                return v->value;
            }
            case E_UN: {
                Value a=Eval(e.lhs);
                if(e.uop==OP_NEG) return Value::Num(-a.num);
                return Value::Num(Truthy(a)?0:1);
            }
            case E_BIN: {
                if(e.bop==OP_AND){ Value a=Eval(e.lhs); if(!Truthy(a)) return Value::Num(0); Value b=Eval(e.rhs); return Value::Num(Truthy(b)?1:0); }
                if(e.bop==OP_OR){  Value a=Eval(e.lhs); if(Truthy(a))  return Value::Num(1); Value b=Eval(e.rhs); return Value::Num(Truthy(b)?1:0); }
                Value a=Eval(e.lhs), b=Eval(e.rhs);
                if(e.bop==OP_ADD){
                    if(a.is_str||b.is_str){
                        char sa[64],sb[64],out[128];
                        ValueToStr(a,sa,64); ValueToStr(b,sb,64);
                        int p=0; fl_append(out,p,128,sa); fl_append(out,p,128,sb);
                        return Value::Str(out);
                    }
                    return Value::Num(a.num+b.num);
                }
                if(a.is_str||b.is_str){
                    /* string'lerde + dışındaki aritmetik operatörler desteklenmez */
                    if(e.bop==OP_EQ)  return Value::Num(fl_streq(a.is_str?a.str:"",b.is_str?b.str:"")?1:0);
                    if(e.bop==OP_NEQ) return Value::Num(fl_streq(a.is_str?a.str:"",b.is_str?b.str:"")?0:1);
                    Fail("cannot use arithmetic/comparison operators on strings (except + and ==/!=)");
                    return Value::Num(0);
                }
                switch(e.bop){
                    case OP_SUB: return Value::Num(a.num-b.num);
                    case OP_MUL: return Value::Num(a.num*b.num);
                    case OP_DIV:
                        if(b.num==0){ Fail("division by zero"); return Value::Num(0); }
                        return Value::Num(a.num/b.num);
                    case OP_MOD: {
                        /* Tam sayı kipi mod (kasıtlı): FireLight'ta tek sayı tipi
                         * double, ve kayan nokta bölme/çarpma ile "bölünebilirlik"
                         * testi (örn. i/3*3==i) yuvarlama hatasından yanlış
                         * sonuç verebiliyor (bkz. test paketindeki not). '%' bu
                         * yüzden long'a yuvarlayıp tam sayı modulo hesaplar —
                         * FizzBuzz gibi bölünebilirlik testleri için doğru olan
                         * budur. */
                        long bi=(long)b.num;
                        if(bi==0){ Fail("division by zero (modulo)"); return Value::Num(0); }
                        long ai=(long)a.num;
                        return Value::Num((double)(ai%bi));
                    }
                    case OP_EQ:  return Value::Num(a.num==b.num?1:0);
                    case OP_NEQ: return Value::Num(a.num!=b.num?1:0);
                    case OP_LT:  return Value::Num(a.num<b.num?1:0);
                    case OP_GT:  return Value::Num(a.num>b.num?1:0);
                    case OP_LE:  return Value::Num(a.num<=b.num?1:0);
                    case OP_GE:  return Value::Num(a.num>=b.num?1:0);
                    default: return Value::Num(0);
                }
            }
        }
        return Value::Num(0);
    }

    void PushDraw(const DrawCmd& c){
        if(draw_count>=MAX_DRAW_CMDS) return; /* sessizce kırp: sonsuz döngüde ekran taşmasın */
        draw_cmds[draw_count++]=c;
    }

    /* ÖNEMLİ: if/while'ın gövdesi (then/else), program->stmts[] dizisinde
     * kendi parent'ının HEMEN ARDINDAN, aynı dizide, ayrı bir alt-dizi
     * olmadan saklanıyor (bkz. Parser::ParseBlock). Yani stmts[then_start..
     * then_end) hem "if'in çalıştırdığı gövde" hem de "dizideki sıradaki
     * ham index aralığı" — bu yüzden if/while'ı işledikten sonra dış döngü
     * `i`'yi gövdenin bittiği yere ATLAMAZSA, gövdedeki statement'lar dış
     * döngü tarafından SIRADAKİ top-level statement'larmış gibi BİR KEZ
     * DAHA çalıştırılır (nested if'lerde katlanarak çoğalır). Bu yüzden
     * her S_IF/S_WHILE sonrası `i`'yi gövdenin son ucuna ilerletiyoruz. */
    void ExecRange(int start,int end){
        for(int i=start;i<end && !runtime_error; i++){
            if(++steps>MAX_STEPS){ Fail("step limit exceeded (infinite loop?)"); return; }
            Stmt& s=prog->stmts[i];
            switch(s.type){
                case S_LET: SetVar(s.var, Eval(s.expr)); break;
                case S_PRINT: {
                    char buf[128]; Value v=Eval(s.expr); ValueToStr(v,buf,128);
                    if(on_print) on_print(print_ctx,buf);
                    break;
                }
                case S_IF: {
                    if(Truthy(Eval(s.expr))) ExecRange(s.then_start,s.then_end);
                    else ExecRange(s.else_start,s.else_end);
                    { int body_end = s.else_end>s.then_end ? s.else_end : s.then_end;
                      if(body_end>i+1) i=body_end-1; }
                    break;
                }
                case S_WHILE: {
                    int guard=0;
                    while(Truthy(Eval(s.expr)) && !runtime_error){
                        ExecRange(s.then_start,s.then_end);
                        if(++guard>MAX_STEPS){ Fail("step limit exceeded (infinite loop?)"); break; }
                    }
                    if(s.then_end>i+1) i=s.then_end-1;
                    break;
                }
                case S_TITLE: { Value v=Eval(s.expr); ValueToStr(v,title,48); break; }
                case S_CLEAR: {
                    DrawCmd c; c.type=D_CLEAR; c.color=ValueToColor(Eval(s.extra_expr[0]));
                    c.x=c.y=c.w=c.h=0; c.text[0]=0; PushDraw(c); break;
                }
                case S_RECT: {
                    DrawCmd c; c.type=D_RECT;
                    c.x=(int)Eval(s.extra_expr[0]).num; c.y=(int)Eval(s.extra_expr[1]).num;
                    c.w=(int)Eval(s.extra_expr[2]).num; c.h=(int)Eval(s.extra_expr[3]).num;
                    c.color=ValueToColor(Eval(s.expr)); c.text[0]=0; PushDraw(c); break;
                }
                case S_PIXEL: {
                    DrawCmd c; c.type=D_PIXEL;
                    c.x=(int)Eval(s.extra_expr[0]).num; c.y=(int)Eval(s.extra_expr[1]).num;
                    c.w=c.h=0; c.color=ValueToColor(Eval(s.expr)); c.text[0]=0; PushDraw(c); break;
                }
                case S_TEXT: {
                    DrawCmd c; c.type=D_TEXT;
                    c.x=(int)Eval(s.extra_expr[0]).num; c.y=(int)Eval(s.extra_expr[1]).num;
                    Value tv=Eval(s.extra_expr[2]); ValueToStr(tv,c.text,64);
                    c.w=c.h=0; c.color=ValueToColor(Eval(s.expr)); PushDraw(c); break;
                }
            }
        }
    }

    void Run(){ ExecRange(0,prog->stmt_count); }
};

/* ── Üst seviye yardımcı: kaynağı #type başlığına göre ayrıştır+çalıştır ──
 * src: tam .usra dosya içeriği (ilk satır "#type GUI" ya da "#type Terminal").
 * Dönüş: başarılıysa true. Hata varsa out_error'a yazılır (lex/parse/runtime). */
static bool DetectType(const char* src, bool& is_gui, int& body_offset){
    /* ilk satırı oku */
    int i=0; char line[32]; int li=0;
    while(src[i]&&src[i]!='\n'&&li<31){ line[li++]=src[i]; i++; }
    line[li]=0;
    if(src[i]=='\n') i++;
    body_offset=i;
    /* satırdaki baştaki/sondaki boşlukları ve \r'yi tolere et */
    int s=0; while(line[s]==' ') s++;
    int e=fl_strlen(line); while(e>s && (line[e-1]==' '||line[e-1]=='\r')) e--;
    char trimmed[32]; int tj=0; for(int k=s;k<e&&tj<31;k++) trimmed[tj++]=line[k]; trimmed[tj]=0;
    if(fl_streq(trimmed,"#type GUI")){ is_gui=true; return true; }
    if(fl_streq(trimmed,"#type Terminal")){ is_gui=false; return true; }
    return false;
}

struct RunResult {
    bool ok;
    bool is_gui;
    char error[128];
};

static RunResult CompileAndRun(const char* src, Program& prog, Interpreter& interp,
                                void (*printer)(void*,const char*), void* ctx){
    RunResult r; r.ok=false; r.is_gui=false; r.error[0]=0;
    bool is_gui; int body_off;
    if(!DetectType(src,is_gui,body_off)){
        fl_strcpy(r.error,"first line must be '#type GUI' or '#type Terminal'",128);
        return r;
    }
    r.is_gui=is_gui;
    static Lexer lex;
    lex.Lex(src+body_off);
    if(lex.error){ fl_strcpy(r.error,lex.error_msg,128); return r; }

    prog.Reset(is_gui);
    Parser parser; parser.lex=&lex; parser.prog=&prog;
    parser.ParseProgram();
    if(prog.error){ fl_strcpy(r.error,prog.error_msg,128); return r; }

    interp.Init(&prog,printer,ctx);
    interp.Run();
    if(interp.runtime_error){ fl_strcpy(r.error,interp.runtime_error_msg,128); return r; }

    r.ok=true;
    return r;
}

} /* namespace firelight */
#endif
