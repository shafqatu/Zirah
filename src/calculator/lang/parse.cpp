// Reading a program: its words (Lexer), then its statements (Parser).
#include "internal.h"

#include <QSet>

namespace calclang {
namespace {

enum class T { Num, Str, Id, Kw, Op, Comma, Semi, Newline, Eof };

struct Token {
    T t = T::Eof;
    QString s;
    double num = 0;
    bool space = false;   // whitespace before it
    int line = 1, col = 1, b = 0, e = 0;
};

const QSet<QString> &keywords()
{
    static const QSet<QString> k = {
        QStringLiteral("if"), QStringLiteral("elseif"), QStringLiteral("else"), QStringLiteral("end"),
        QStringLiteral("for"), QStringLiteral("while"), QStringLiteral("break"), QStringLiteral("continue"),
        QStringLiteral("return"), QStringLiteral("function"), QStringLiteral("switch"), QStringLiteral("case"),
        QStringLiteral("otherwise"), QStringLiteral("endfor"), QStringLiteral("endwhile"), QStringLiteral("endif"),
        QStringLiteral("endfunction"), QStringLiteral("endswitch"),
    };
    return k;
}

bool isEndWord(const QString &s)
{
    return s == QLatin1String("end") || s == QLatin1String("endfor") || s == QLatin1String("endwhile")
           || s == QLatin1String("endif") || s == QLatin1String("endfunction") || s == QLatin1String("endswitch");
}

[[noreturn]] void failAt(const QString &message, int line, int col)
{
    Error e;
    e.message = message;
    e.line = line;
    e.column = col;
    throw e;
}

bool isIdStart(QChar c) { return c.isLetter() || c == QLatin1Char('_'); }
bool isIdChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }
bool isDigit(QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); }

class Lexer {
  public:
    explicit Lexer(const QString &src) : s(src) {}

    std::vector<Token> run()
    {
        blockComments();
        while (i < s.size()) {
            const QChar c = s[i];
            if (c == QLatin1Char(' ') || c == QLatin1Char('\t') || c == QLatin1Char('\r') || c == QChar(0xA0)) {
                ++i;
                space = true;
                continue;
            }
            if (c == QLatin1Char('.') && at(i + 1) == QLatin1Char('.') && at(i + 2) == QLatin1Char('.')) {
                // ... joins the next line to this one
                while (i < s.size() && s[i] != QLatin1Char('\n'))
                    ++i;
                if (i < s.size())
                    newLine();
                space = true;
                continue;
            }
            if (c == QLatin1Char('%') || c == QLatin1Char('#')) {
                while (i < s.size() && s[i] != QLatin1Char('\n'))
                    ++i;
                continue;
            }
            if (c == QLatin1Char('\n')) {
                const int b = i;
                if (inBrackets())
                    push(T::Semi, QStringLiteral(";"), b, b + 1);
                else
                    push(T::Newline, QStringLiteral("\n"), b, b + 1);
                newLine();
                continue;
            }
            if (isDigit(c) || (c == QLatin1Char('.') && isDigit(at(i + 1)))) {
                number();
                continue;
            }
            if (isIdStart(c)) {
                const int b = i;
                while (i < s.size() && isIdChar(s[i]))
                    ++i;
                const QString word = s.mid(b, i - b);
                separate();
                push(keywords().contains(word) ? T::Kw : T::Id, word, b, i);
                continue;
            }
            if (c == QLatin1Char('"')) {
                separate();
                string(QLatin1Char('"'));
                continue;
            }
            if (c == QLatin1Char('\'')) {
                if (prevEndsValue() && (!space || !inBrackets())) {
                    push(T::Op, QStringLiteral("'"), i, i + 1);
                    ++i;
                } else {
                    separate();
                    string(QLatin1Char('\''));
                }
                continue;
            }
            op();
        }
        Token eof;
        eof.t = T::Eof;
        eof.line = line;
        eof.col = i - lineStart + 1;
        eof.b = eof.e = int(s.size());
        out.push_back(eof);
        return std::move(out);
    }

  private:
    const QString &s;
    int i = 0, line = 1, lineStart = 0;
    bool space = false;
    std::vector<QChar> stack;   // ( [ {
    std::vector<Token> out;

    QChar at(int k) const { return k < s.size() ? s[k] : QChar(); }
    bool inBrackets() const { return !stack.empty() && stack.back() != QLatin1Char('('); }

    void newLine()
    {
        ++i;   // the \n
        ++line;
        lineStart = i;
        space = true;
        blockComments();
    }

    // %{ … %} (or #{ … #}) on lines of their own, nested as needed
    void blockComments()
    {
        auto lineAt = [&](int from, int &next) {
            int e = s.indexOf(QLatin1Char('\n'), from);
            if (e < 0)
                e = int(s.size());
            next = e;
            return s.mid(from, e - from).trimmed();
        };
        int next = 0;
        QString l = lineAt(i, next);
        if (l != QLatin1String("%{") && l != QLatin1String("#{"))
            return;
        int depth = 0;
        int pos = i;
        for (;;) {
            l = lineAt(pos, next);
            if (l == QLatin1String("%{") || l == QLatin1String("#{"))
                ++depth;
            else if (l == QLatin1String("%}") || l == QLatin1String("#}"))
                --depth;
            if (next >= s.size()) {
                i = int(s.size());
                return;
            }
            pos = next + 1;
            ++line;
            if (depth == 0)
                break;
        }
        i = pos;
        lineStart = pos;
        blockComments();
    }

    bool prevEndsValue() const
    {
        if (out.empty())
            return false;
        const Token &p = out.back();
        switch (p.t) {
        case T::Num:
        case T::Str:
        case T::Id:
            return true;
        case T::Kw:
            return p.s == QLatin1String("end") && !stack.empty();
        case T::Op:
            return p.s == QLatin1String(")") || p.s == QLatin1String("]") || p.s == QLatin1String("}")
                   || p.s == QLatin1String("'") || p.s == QLatin1String(".'");
        default:
            return false;
        }
    }

    // Inside [ ], "1 2" is two numbers: a comma goes between them.
    void separate()
    {
        if (inBrackets() && space && prevEndsValue())
            push(T::Comma, QStringLiteral(","), i, i);
    }

    void push(T t, const QString &text, int b, int e)
    {
        Token k;
        k.t = t;
        k.s = text;
        k.space = space;
        k.line = line;
        k.col = b - lineStart + 1;
        k.b = b;
        k.e = e;
        out.push_back(k);
        space = false;
    }

    void number()
    {
        const int b = i;
        while (isDigit(at(i)))
            ++i;
        if (at(i) == QLatin1Char('.') && !QStringLiteral("*/\\^'.").contains(at(i + 1))) {
            ++i;
            while (isDigit(at(i)))
                ++i;
        }
        if ((at(i) == QLatin1Char('e') || at(i) == QLatin1Char('E'))
            && (isDigit(at(i + 1)) || ((at(i + 1) == QLatin1Char('+') || at(i + 1) == QLatin1Char('-')) && isDigit(at(i + 2))))) {
            i += 2;
            while (isDigit(at(i)))
                ++i;
        }
        const QString text = s.mid(b, i - b);
        if (isIdStart(at(i))) {
            int e = i;
            while (e < s.size() && isIdChar(s[e]))
                ++e;
            const QString word = s.mid(i, e - i);
            if (word == QLatin1String("i") || word == QLatin1String("j"))
                failAt(QCoreApplication::translate("Program", "Programs work with real numbers only, so %1 can't be used.")
                           .arg(text + word),
                       line, b - lineStart + 1);
            failAt(QCoreApplication::translate("Program", "Put * between %1 and %2 to multiply them.").arg(text, word), line,
                   b - lineStart + 1);
        }
        separate();
        push(T::Num, text, b, i);
        out.back().num = text.toDouble();
    }

    void string(QChar quote)
    {
        const int b = i;
        const int col = i - lineStart + 1;
        ++i;
        QString text;
        for (;;) {
            if (i >= s.size() || s[i] == QLatin1Char('\n'))
                failAt(QCoreApplication::translate("Program", "This text has no closing quote."), line, col);
            const QChar c = s[i];
            if (c == quote) {
                if (at(i + 1) == quote) {   // "" or '' is the quote itself
                    text += quote;
                    i += 2;
                    continue;
                }
                ++i;
                break;
            }
            if (c == QLatin1Char('\\') && quote == QLatin1Char('"') && i + 1 < s.size()) {
                const QChar n = s[i + 1];
                i += 2;
                switch (n.unicode()) {
                case 'n': text += QLatin1Char('\n'); break;
                case 't': text += QLatin1Char('\t'); break;
                case 'r': text += QLatin1Char('\r'); break;
                case 'a': text += QChar(7); break;
                case '0': text += QChar(0); break;
                case '\\': text += QLatin1Char('\\'); break;
                case '"': text += QLatin1Char('"'); break;
                case '\'': text += QLatin1Char('\''); break;
                case '\n': --i; break;   // a lone \ at the end of the line
                default: text += QLatin1Char('\\'); text += n; break;
                }
                continue;
            }
            text += c;
            ++i;
        }
        push(T::Str, text, b, i);
    }

    void op()
    {
        static const char *two[] = {".*", "./", ".\\", ".^", ".'", "==", "~=", "!=", "<=", ">=", "&&", "||"};
        const int b = i;
        for (const char *o : two) {
            if (s.mid(i, 2) == QLatin1String(o)) {
                const QString text = QLatin1String(o);
                if (text == QLatin1String(".'") && !prevEndsValue())
                    break;
                i += 2;
                push(T::Op, text == QLatin1String("!=") ? QStringLiteral("~=") : text, b, i);
                return;
            }
        }
        const QChar c = s[i];
        const QString one = QStringLiteral("+-*/\\^<>&|~!=():,;[]{}@");
        if (!one.contains(c)) {
            failAt(QCoreApplication::translate("Program", "The character %1 can't be used here.").arg(c), line,
                   i - lineStart + 1);
        }
        // Inside [ ], "1 -2" is two numbers but "1 - 2" is one.
        if (c == QLatin1Char('+') || c == QLatin1Char('-')) {
            const QChar n = at(i + 1);
            if (n != QLatin1Char(' ') && n != QLatin1Char('\t') && n != QLatin1Char('='))
                separate();
        } else if (c == QLatin1Char('~') || c == QLatin1Char('!')) {
            separate();
        } else if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('{') || c == QLatin1Char('@')) {
            separate();
        }
        ++i;
        if (c == QLatin1Char(',')) {
            push(T::Comma, QStringLiteral(","), b, i);
            return;
        }
        if (c == QLatin1Char(';')) {
            push(T::Semi, QStringLiteral(";"), b, i);
            return;
        }
        push(T::Op, c == QLatin1Char('!') ? QStringLiteral("~") : QString(c), b, i);
        if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('{'))
            stack.push_back(c);
        else if ((c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}')) && !stack.empty())
            stack.pop_back();
    }
};

class Parser {
  public:
    Parser(std::vector<Token> &&tokens, Names &names, std::shared_ptr<const QString> source)
        : tk(std::move(tokens)), names(names), source(std::move(source))
    {
    }

    Program program()
    {
        Program prog;
        prog.source = source;
        prog.stmts = block();
        if (cur().t != T::Eof)
            stray();
        prog.functions = std::move(functions);
        return prog;
    }

  private:
    std::vector<Token> tk;
    size_t p = 0;
    Names &names;
    std::shared_ptr<const QString> source;
    std::vector<std::shared_ptr<Function>> functions;
    int blockDepth = 0, loopDepth = 0, indexDepth = 0;
    int nesting = 0;
    bool inFunction = false;
    struct Open {
        QString word;
        int line;
    };
    std::vector<Open> open;

    const Token &cur() const { return tk[p]; }
    const Token &peek(size_t k = 1) const { return tk[std::min(p + k, tk.size() - 1)]; }
    const Token &prev() const { return tk[p ? p - 1 : 0]; }
    bool isOp(const char *o) const { return cur().t == T::Op && cur().s == QLatin1String(o); }
    bool isKw(const char *k) const { return cur().t == T::Kw && cur().s == QLatin1String(k); }
    bool atEndWord() const
    {
        const Token &t = cur();
        return t.t == T::Kw
               && (isEndWord(t.s) || t.s == QLatin1String("else") || t.s == QLatin1String("elseif")
                   || t.s == QLatin1String("case") || t.s == QLatin1String("otherwise"));
    }

    [[noreturn]] void failHere(const QString &message) { failAt(message, cur().line, cur().col); }
    [[noreturn]] void failTok(const QString &message, const Token &t) { failAt(message, t.line, t.col); }

    // One level down for each bracket, sign or block inside another: a file of
    // ((((… or if … if … (a .calc may be 1 MB) went down until the stack ran out
    // and the Calculator crashed; past kMaxNesting it's a mistake (25 Dec 2026)
    struct Deeper {
        Parser &ps;
        explicit Deeper(Parser &parser) : ps(parser)
        {
            if (++ps.nesting > kMaxNesting) {
                --ps.nesting;
                ps.failHere(QCoreApplication::translate("Program", "Brackets, signs or blocks go more than %1 deep here.").arg(kMaxNesting));
            }
        }
        ~Deeper() { --ps.nesting; }
    };

    // something that can't go where it is
    [[noreturn]] void unexpected()
    {
        const Token &t = cur();
        if (t.t == T::Eof || t.t == T::Newline) {
            if (p == 0)
                failHere(QCoreApplication::translate("Program", "Something is missing here."));
            failTok(QCoreApplication::translate("Program", "Something is missing after %1.").arg(prev().s), prev());
        }
        failHere(QCoreApplication::translate("Program", "%1 can't go here.").arg(t.s));
    }

    // an end, else, case … with nothing open for it
    [[noreturn]] void stray()
    {
        const Token &t = cur();
        if (t.s == QLatin1String("else") || t.s == QLatin1String("elseif"))
            failHere(QCoreApplication::translate("Program", "This %1 has no if before it.").arg(t.s));
        if (t.s == QLatin1String("case") || t.s == QLatin1String("otherwise"))
            failHere(QCoreApplication::translate("Program", "This %1 has no switch before it.").arg(t.s));
        failHere(QCoreApplication::translate("Program", "This %1 has nothing to close.").arg(t.s));
    }

    NodeP node(N k, const Token &t)
    {
        auto n = std::make_unique<Node>();
        n->k = k;
        n->line = t.line;
        n->col = t.col;
        n->b = t.b;
        n->e = t.e;
        n->src = source.get();
        return n;
    }
    void finish(Node *n, int b) { n->b = b, n->e = prev().e; }

    void skipSeparators()
    {
        while (cur().t == T::Newline || cur().t == T::Semi || cur().t == T::Comma)
            ++p;
    }
    // after if x, for k = …, while …: an optional , ; or new line
    void skipHeader()
    {
        if (cur().t == T::Newline || cur().t == T::Semi || cur().t == T::Comma)
            ++p;
    }

    Block block()
    {
        const Deeper deeper(*this);
        Block out;
        for (;;) {
            skipSeparators();
            if (cur().t == T::Eof || atEndWord())
                return out;
            if (StmtP s = statement())
                out.push_back(std::move(s));
        }
    }

    StmtP make(S k, const Token &t)
    {
        auto s = std::make_unique<Stmt>();
        s->k = k;
        s->line = t.line;
        s->col = t.col;
        return s;
    }

    void endStatement(Stmt &s)
    {
        const Token &t = cur();
        if (t.t == T::Semi) {
            s.print = false;
            ++p;
        } else if (t.t == T::Comma || t.t == T::Newline) {
            ++p;
        } else if (t.t != T::Eof && !atEndWord()) {
            unexpected();
        }
    }

    // the end of an if, for, while, switch or function
    void closeBlock(const Token &kw, const char *alt)
    {
        const Token &t = cur();
        if (t.t == T::Kw && (t.s == QLatin1String("end") || t.s == QLatin1String(alt))) {
            ++p;
            open.pop_back();
            if (cur().t == T::Semi || cur().t == T::Comma || cur().t == T::Newline)
                ++p;
            return;
        }
        if (t.t == T::Eof)
            failTok(QCoreApplication::translate("Program", "This %1 has no end.").arg(kw.s), kw);
        if (isEndWord(t.s))
            failHere(QCoreApplication::translate("Program", "This %1 doesn't fit the %2 on line %3.")
                         .arg(t.s, kw.s)
                         .arg(kw.line));
        stray();
    }

    StmtP statement()
    {
        const Token &t = cur();
        if (t.t == T::Kw) {
            const QString &w = t.s;
            if (w == QLatin1String("if"))
                return ifStatement();
            if (w == QLatin1String("for"))
                return forStatement();
            if (w == QLatin1String("while"))
                return whileStatement();
            if (w == QLatin1String("switch"))
                return switchStatement();
            if (w == QLatin1String("break") || w == QLatin1String("continue")) {
                if (loopDepth == 0)
                    failHere(QCoreApplication::translate("Program", "%1 only works inside a for or while loop.").arg(w));
                StmtP s = make(w == QLatin1String("break") ? S::Break : S::Continue, t);
                ++p;
                endStatement(*s);
                return s;
            }
            if (w == QLatin1String("return")) {
                StmtP s = make(S::Return, t);
                ++p;
                endStatement(*s);
                return s;
            }
            if (w == QLatin1String("function")) {
                if (inFunction)
                    failHere(QCoreApplication::translate("Program",
                                                         "A function can't be made inside another one. Close the first "
                                                         "with end."));
                if (blockDepth > 0)
                    failHere(QCoreApplication::translate("Program", "A function can't be made inside if, for, while or switch."));
                functionDefinition();
                return nullptr;
            }
            stray();
        }
        if (t.t == T::Op && t.s == QLatin1String("[") && multiAssignAhead())
            return multiAssign();
        if (t.t == T::Id && commandAhead())
            return command();

        StmtP s = make(S::Expr, t);
        NodeP e = expr();
        if (isOp("=")) {
            ++p;
            s->k = S::Assign;
            s->lhs.push_back(lvalue(std::move(e)));
            s->expr = expr();
            if (isOp("="))
                failHere(QCoreApplication::translate("Program", "One = at a time: x = 5 stores 5 in x."));
        } else {
            s->expr = std::move(e);
        }
        endStatement(*s);
        return s;
    }

    LValue lvalue(NodeP e)
    {
        LValue lv;
        const Node *base = e->k == N::Index ? e->kids[0].get() : e.get();
        if (base->k != N::Id) {
            failAt(QCoreApplication::translate("Program", "Only a name can go on the left of =, like x = 5."), e->line,
                   e->col);
        }
        lv.id = base->id;
        lv.name = names.list.at(base->id);
        lv.node = std::move(e);
        return lv;
    }

    bool multiAssignAhead() const
    {
        int depth = 0;
        for (size_t k = p; k < tk.size(); ++k) {
            const Token &t = tk[k];
            if (t.t == T::Eof || (t.t == T::Newline && depth == 0))
                return false;
            if (t.t == T::Op) {
                if (t.s == QLatin1String("[") || t.s == QLatin1String("(") || t.s == QLatin1String("{"))
                    ++depth;
                else if (t.s == QLatin1String("]") || t.s == QLatin1String(")") || t.s == QLatin1String("}")) {
                    if (--depth == 0) {
                        const Token &n = tk[std::min(k + 1, tk.size() - 1)];
                        return n.t == T::Op && n.s == QLatin1String("=");
                    }
                }
            }
        }
        return false;
    }

    StmtP multiAssign()
    {
        const Token open = cur();
        StmtP s = make(S::Multi, open);
        ++p;
        for (;;) {
            if (isOp("]")) {
                ++p;
                break;
            }
            if (cur().t == T::Comma) {
                ++p;
                continue;
            }
            if (isOp("~")) {
                LValue lv;
                lv.skip = true;
                s->lhs.push_back(std::move(lv));
                ++p;
                continue;
            }
            if (cur().t == T::Id) {
                s->lhs.push_back(lvalue(postfix()));
                continue;
            }
            failHere(QCoreApplication::translate("Program", "Only names can go on the left of =, like [r, c] = size(A)."));
        }
        ++p;   // =
        s->expr = expr();
        endStatement(*s);
        return s;
    }

    // hold on, clear x y, close all, format long …
    bool commandAhead() const
    {
        static const QSet<QString> words = {
            QStringLiteral("hold"), QStringLiteral("clc"), QStringLiteral("clear"), QStringLiteral("close"),
            QStringLiteral("figure"), QStringLiteral("grid"), QStringLiteral("format"), QStringLiteral("axis"),
            QStringLiteral("legend"), QStringLiteral("clf"),
        };
        if (!words.contains(cur().s))
            return false;
        const Token &n = peek(1);
        if (!(n.t == T::Id || n.t == T::Num) || !n.space)
            return false;
        const Token &n2 = peek(2);
        return !(n2.t == T::Op && (n2.s == QLatin1String("=") || n2.s == QLatin1String("(")));
    }

    StmtP command()
    {
        StmtP s = make(S::Command, cur());
        s->name = cur().s;
        ++p;
        while (cur().t == T::Id || cur().t == T::Num) {
            s->words << cur().s;
            ++p;
        }
        endStatement(*s);
        return s;
    }

    NodeP condition()
    {
        NodeP e = expr();
        if (isOp("="))
            failHere(QCoreApplication::translate("Program", "To compare, use ==. A single = stores a value."));
        skipHeader();
        return e;
    }

    StmtP ifStatement()
    {
        const Token kw = cur();
        StmtP s = make(S::If, kw);
        ++p;
        open.push_back({kw.s, kw.line});
        ++blockDepth;
        Clause first;
        first.cond = condition();
        first.body = block();
        s->clauses.push_back(std::move(first));
        while (isKw("elseif")) {
            ++p;
            Clause c;
            c.cond = condition();
            c.body = block();
            s->clauses.push_back(std::move(c));
        }
        if (isKw("else")) {
            ++p;
            Clause c;
            c.body = block();
            s->clauses.push_back(std::move(c));
        }
        --blockDepth;
        closeBlock(kw, "endif");
        return s;
    }

    StmtP forStatement()
    {
        const Token kw = cur();
        StmtP s = make(S::For, kw);
        ++p;
        bool paren = false;
        if (isOp("(") && peek(1).t == T::Id && peek(2).t == T::Op && peek(2).s == QLatin1String("=")) {
            paren = true;
            ++p;
        }
        if (cur().t != T::Id || !(peek(1).t == T::Op && peek(1).s == QLatin1String("=")))
            failTok(QCoreApplication::translate("Program", "for needs a name to count with, like for k = 1:10."), kw);
        LValue lv;
        lv.id = names.intern(cur().s);
        lv.name = cur().s;
        lv.node = node(N::Id, cur());
        lv.node->id = lv.id;
        s->lhs.push_back(std::move(lv));
        p += 2;
        s->expr = expr();
        if (paren) {
            if (!isOp(")"))
                failTok(QCoreApplication::translate("Program", "This ( has no matching )."), kw);
            ++p;
        }
        skipHeader();
        open.push_back({kw.s, kw.line});
        ++blockDepth;
        ++loopDepth;
        s->body = block();
        --loopDepth;
        --blockDepth;
        closeBlock(kw, "endfor");
        return s;
    }

    StmtP whileStatement()
    {
        const Token kw = cur();
        StmtP s = make(S::While, kw);
        ++p;
        s->expr = condition();
        open.push_back({kw.s, kw.line});
        ++blockDepth;
        ++loopDepth;
        s->body = block();
        --loopDepth;
        --blockDepth;
        closeBlock(kw, "endwhile");
        return s;
    }

    StmtP switchStatement()
    {
        const Token kw = cur();
        StmtP s = make(S::Switch, kw);
        ++p;
        s->expr = expr();
        skipSeparators();
        open.push_back({kw.s, kw.line});
        ++blockDepth;
        bool otherwise = false;
        while (isKw("case") || isKw("otherwise")) {
            if (otherwise)
                failHere(QCoreApplication::translate("Program", "otherwise has to come after every case."));
            Clause c;
            if (isKw("otherwise")) {
                otherwise = true;
                ++p;
            } else {
                ++p;
                if (isOp("{")) {
                    const Token brace = cur();
                    ++p;
                    for (;;) {
                        if (cur().t == T::Comma || cur().t == T::Semi) {
                            ++p;
                            continue;
                        }
                        if (isOp("}")) {
                            ++p;
                            break;
                        }
                        if (cur().t == T::Eof || cur().t == T::Newline)
                            failTok(QCoreApplication::translate("Program", "This { has no matching }."), brace);
                        c.cases.push_back(expr());
                    }
                } else {
                    c.cases.push_back(expr());
                }
                skipHeader();
            }
            c.body = block();
            s->clauses.push_back(std::move(c));
        }
        --blockDepth;
        closeBlock(kw, "endswitch");
        return s;
    }

    void functionDefinition()
    {
        const Token kw = cur();
        ++p;
        auto f = std::make_shared<Function>();
        f->line = kw.line;
        f->source = source;
        auto bad = [&]() {
            failTok(QCoreApplication::translate("Program", "A function starts like this: function answer = name(a, b)"), kw);
        };
        if (isOp("[")) {
            ++p;
            for (;;) {
                if (isOp("]")) {
                    ++p;
                    break;
                }
                if (cur().t == T::Comma) {
                    ++p;
                    continue;
                }
                if (cur().t != T::Id)
                    bad();
                f->outs.push_back(names.intern(cur().s));
                f->outNames << cur().s;
                ++p;
            }
            if (!isOp("="))
                bad();
            ++p;
            if (cur().t != T::Id)
                bad();
            f->name = cur().s;
            ++p;
        } else {
            if (cur().t != T::Id)
                bad();
            const QString first = cur().s;
            ++p;
            if (isOp("=")) {
                ++p;
                if (cur().t != T::Id)
                    bad();
                f->outs.push_back(names.intern(first));
                f->outNames << first;
                f->name = cur().s;
                ++p;
            } else {
                f->name = first;
            }
        }
        f->id = names.intern(f->name);
        if (isOp("(")) {
            ++p;
            for (;;) {
                if (isOp(")")) {
                    ++p;
                    break;
                }
                if (cur().t == T::Comma) {
                    ++p;
                    continue;
                }
                if (isOp("~")) {
                    f->params.push_back(-1);
                    ++p;
                    continue;
                }
                if (cur().t != T::Id)
                    bad();
                f->params.push_back(names.intern(cur().s));
                ++p;
            }
        }
        skipHeader();
        for (const auto &other : functions) {
            if (other->name == f->name)
                failTok(QCoreApplication::translate("Program", "There are two functions called %1 (lines %2 and %3).")
                            .arg(f->name)
                            .arg(other->line)
                            .arg(f->line),
                        kw);
        }
        open.push_back({kw.s, kw.line});
        inFunction = true;
        const int savedLoops = loopDepth;
        loopDepth = 0;
        f->body = block();
        loopDepth = savedLoops;
        inFunction = false;
        closeBlock(kw, "endfunction");
        functions.push_back(f);
    }

    // ---- expressions ----

    NodeP bin(N k, int op, NodeP l, NodeP r, const Token &t)
    {
        NodeP n = node(k, t);
        n->op = (unsigned char)op;
        n->b = l->b;
        n->e = r->e;
        n->kids.push_back(std::move(l));
        n->kids.push_back(std::move(r));
        return n;
    }

    NodeP expr()
    {
        const Deeper deeper(*this);
        return orOr();
    }

    NodeP orOr()
    {
        NodeP l = andAnd();
        while (isOp("||")) {
            const Token t = cur();
            ++p;
            l = bin(N::OrOr, 0, std::move(l), andAnd(), t);
        }
        return l;
    }
    NodeP andAnd()
    {
        NodeP l = elemOr();
        while (isOp("&&")) {
            const Token t = cur();
            ++p;
            l = bin(N::AndAnd, 0, std::move(l), elemOr(), t);
        }
        return l;
    }
    NodeP elemOr()
    {
        NodeP l = elemAnd();
        while (isOp("|")) {
            const Token t = cur();
            ++p;
            l = bin(N::Bin, OOr, std::move(l), elemAnd(), t);
        }
        return l;
    }
    NodeP elemAnd()
    {
        NodeP l = comparison();
        while (isOp("&")) {
            const Token t = cur();
            ++p;
            l = bin(N::Bin, OAnd, std::move(l), comparison(), t);
        }
        return l;
    }
    NodeP comparison()
    {
        NodeP l = rangeExpr();
        for (;;) {
            int op = -1;
            if (isOp("=="))
                op = OEq;
            else if (isOp("~="))
                op = ONe;
            else if (isOp("<"))
                op = OLt;
            else if (isOp("<="))
                op = OLe;
            else if (isOp(">"))
                op = OGt;
            else if (isOp(">="))
                op = OGe;
            if (op < 0)
                return l;
            const Token t = cur();
            ++p;
            l = bin(N::Bin, op, std::move(l), rangeExpr(), t);
        }
    }
    NodeP rangeExpr()
    {
        NodeP l = additive();
        if (!isOp(":"))
            return l;
        const Token t = cur();
        ++p;
        NodeP m = additive();
        NodeP n = node(N::Range, t);
        n->b = l->b;
        n->kids.push_back(std::move(l));
        n->kids.push_back(std::move(m));
        if (isOp(":")) {
            ++p;
            n->kids.push_back(additive());
        }
        n->e = n->kids.back()->e;
        return n;
    }
    NodeP additive()
    {
        NodeP l = multiplicative();
        for (;;) {
            int op = -1;
            if (isOp("+"))
                op = OAdd;
            else if (isOp("-"))
                op = OSub;
            if (op < 0)
                return l;
            const Token t = cur();
            ++p;
            l = bin(N::Bin, op, std::move(l), multiplicative(), t);
        }
    }
    NodeP multiplicative()
    {
        NodeP l = unaryExpr();
        for (;;) {
            int op = -1;
            if (isOp("*"))
                op = OMul;
            else if (isOp("/"))
                op = ODiv;
            else if (isOp("\\"))
                op = OLDiv;
            else if (isOp(".*"))
                op = OEMul;
            else if (isOp("./"))
                op = OEDiv;
            else if (isOp(".\\"))
                op = OELDiv;
            if (op < 0)
                return l;
            const Token t = cur();
            ++p;
            l = bin(N::Bin, op, std::move(l), unaryExpr(), t);
        }
    }
    NodeP prefix(NodeP (Parser::*operand)())
    {
        const Deeper deeper(*this);
        const Token t = cur();
        int op = isOp("-") ? ONeg : isOp("+") ? OPlus : ONot;
        ++p;
        NodeP a = (this->*operand)();
        NodeP n = node(N::Un, t);
        n->op = (unsigned char)op;
        n->e = a->e;
        n->kids.push_back(std::move(a));
        return n;
    }
    NodeP unaryExpr()
    {
        if (isOp("-") || isOp("+") || isOp("~"))
            return prefix(&Parser::unaryExpr);
        return power();
    }
    NodeP power()
    {
        NodeP l = postfix();
        while (isOp("^") || isOp(".^")) {
            const Token t = cur();
            const int op = isOp("^") ? OPow : OEPow;
            ++p;
            l = bin(N::Bin, op, std::move(l), powerOperand(), t);
        }
        return l;
    }
    NodeP powerOperand()
    {
        if (isOp("-") || isOp("+") || isOp("~"))
            return prefix(&Parser::powerOperand);
        return postfix();
    }
    NodeP postfix()
    {
        NodeP n = primary();
        for (;;) {
            if (isOp("(")) {
                n = arguments(std::move(n));
            } else if (isOp("'") || isOp(".'")) {
                NodeP t = node(N::Post, cur());
                t->op = OTrans;
                t->b = n->b;
                t->e = cur().e;
                t->kids.push_back(std::move(n));
                n = std::move(t);
                ++p;
            } else if (isOp("{")) {
                failHere(QCoreApplication::translate("Program", "Braces { } can't pick numbers; use ( ), like v(2)."));
            } else {
                return n;
            }
        }
    }
    NodeP arguments(NodeP base)
    {
        const Token open = cur();
        ++p;
        NodeP n = node(N::Index, open);
        n->line = base->line;
        n->col = base->col;
        n->b = base->b;
        n->kids.push_back(std::move(base));
        ++indexDepth;
        if (!isOp(")")) {
            for (;;) {
                if (isOp(":") && (peek(1).t == T::Comma || (peek(1).t == T::Op && peek(1).s == QLatin1String(")")))) {
                    n->kids.push_back(node(N::Colon, cur()));
                    ++p;
                } else {
                    n->kids.push_back(expr());
                }
                if (cur().t == T::Comma) {
                    ++p;
                    continue;
                }
                if (isOp(")"))
                    break;
                if (cur().t == T::Eof || cur().t == T::Newline || cur().t == T::Semi)
                    failTok(QCoreApplication::translate("Program", "This ( has no matching )."), open);
                unexpected();
            }
        }
        --indexDepth;
        ++p;
        n->e = prev().e;
        return n;
    }
    NodeP primary()
    {
        const Token t = cur();
        switch (t.t) {
        case T::Num: {
            NodeP n = node(N::Num, t);
            n->num = t.num;
            n->konst = Value::num(t.num);
            ++p;
            return n;
        }
        case T::Str: {
            NodeP n = node(N::Str, t);
            n->konst = Value::text(t.s);
            ++p;
            return n;
        }
        case T::Id: {
            NodeP n = node(N::Id, t);
            n->id = names.intern(t.s);
            ++p;
            return n;
        }
        case T::Kw:
            if (t.s == QLatin1String("end") && indexDepth > 0) {
                ++p;
                return node(N::End, t);
            }
            if (t.s == QLatin1String("end"))
                failHere(QCoreApplication::translate("Program", "end only works inside an index, like v(end)."));
            break;
        case T::Op:
            if (t.s == QLatin1String("(")) {
                ++p;
                const int savedDepth = indexDepth;
                NodeP e = expr();
                indexDepth = savedDepth;
                if (!isOp(")")) {
                    if (cur().t == T::Eof || cur().t == T::Newline || cur().t == T::Semi)
                        failTok(QCoreApplication::translate("Program", "This ( has no matching )."), t);
                    unexpected();
                }
                ++p;
                e->b = t.b;
                e->e = prev().e;
                return e;
            }
            if (t.s == QLatin1String("["))
                return matrix();
            if (t.s == QLatin1String("@"))
                failHere(QCoreApplication::translate("Program",
                                                     "Functions made with @ aren't part of Programs; write function … "
                                                     "end instead."));
            if (t.s == QLatin1String(":") && indexDepth > 0) {
                ++p;
                return node(N::Colon, t);
            }
            break;
        default:
            break;
        }
        unexpected();
    }
    NodeP matrix()
    {
        const Token open = cur();
        ++p;
        NodeP n = node(N::Matrix, open);
        std::vector<NodeP> row;
        for (;;) {
            const Token &t = cur();
            if (isOp("]")) {
                ++p;
                break;
            }
            if (t.t == T::Comma) {
                ++p;
                continue;
            }
            if (t.t == T::Semi) {
                ++p;
                if (!row.empty())
                    n->rows.push_back(std::move(row));
                row.clear();
                continue;
            }
            if (t.t == T::Eof || t.t == T::Newline)
                failTok(QCoreApplication::translate("Program", "This [ has no matching ]."), open);
            row.push_back(expr());
            const Token &a = cur();
            if (!(a.t == T::Comma || a.t == T::Semi || (a.t == T::Op && a.s == QLatin1String("]")))) {
                if (a.t == T::Eof || a.t == T::Newline)
                    failTok(QCoreApplication::translate("Program", "This [ has no matching ]."), open);
                unexpected();
            }
        }
        if (!row.empty())
            n->rows.push_back(std::move(row));
        n->e = prev().e;
        return n;
    }
};

} // namespace

// A chain written out (1+1+1+…, x''''…) is made by the parser's loops into a
// tree as deep as it is long; letting go of it node by node went one level down
// the stack per node and crashed. Its nodes are let go of one after another
// instead (25 Dec 2026)
Node::~Node()
{
    std::vector<NodeP> rest;
    const auto takeKids = [&rest](Node &n) {
        for (NodeP &k : n.kids)
            if (k)
                rest.push_back(std::move(k));
        for (auto &row : n.rows)
            for (NodeP &k : row)
                if (k)
                    rest.push_back(std::move(k));
    };
    takeKids(*this);
    while (!rest.empty()) {
        NodeP n = std::move(rest.back());
        rest.pop_back();
        takeKids(*n);
    }   // (each goes with no kids left, so without going down)
}

Program parse(const QString &text, Names &names)
{
    auto source = std::make_shared<const QString>(text);
    Lexer lexer(*source);
    std::vector<Token> tokens = lexer.run();
    Parser parser(std::move(tokens), names, source);
    return parser.program();
}

} // namespace calclang
