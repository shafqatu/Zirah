#pragma once
// The colours of the professor's code, a line at a time (0.9.8; the user,
// 25 Dec: "also if possible support syntax highlights"). Pure, for the tests
// (tests/tst_ask.cpp); codecolours.h paints with it. The language is the one
// the answer names after its ``` (python, bash, json…), else a guess from the
// code; one Zirah doesn't know gets its strings and numbers coloured only.
// Never more than colours: the text is kept as it is, so copying it gives the
// code exactly.
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace codetokens {

enum Kind { Keyword, String, Comment, Number, Type, Func };
struct Span {
    int start;
    int length;
    Kind kind;
};

enum Family { Plain, CLike, Python, Shell, Sql, Yaml, Json, Markup, Css, Ini, Diff };

struct Lang {
    Family family = Plain;
    QSet<QString> keywords;
    bool backtick = false;   // `…` strings, also over lines (JavaScript, Go)
    bool caseless = false;   // keywords in any case (SQL, Dockerfile, PowerShell)
    bool capsTypes = false;  // Capitalised words are types (C-like languages)
    QString name;            // the family's short name, for the tests
};

// What a line leaves open for the next
enum State { Normal = 0, InBlockComment = 1, InTripleDouble = 2, InTripleSingle = 3, InMarkupComment = 4, InBacktick = 5 };

inline QSet<QString> wordSet(const char *list)
{
    QSet<QString> s;
    for (const QString &w : QString::fromLatin1(list).split(u' ', Qt::SkipEmptyParts)) s.insert(w);
    return s;
}

namespace detail {
inline const char *kC = "auto break case char const continue default do double else enum extern float for goto if inline int long register "
                        "return short signed sizeof static struct switch typedef union unsigned void volatile while bool true false nullptr NULL "
                        "class namespace template typename public private protected virtual override final new delete this using try catch "
                        "throw noexcept constexpr explicit friend operator";
inline const char *kJava = "abstract boolean break byte case catch char class const continue default do double else enum extends final finally "
                           "float for if implements import instanceof int interface long native new null package private protected public return "
                           "short static super switch synchronized this throw throws try void volatile while true false var val fun object when is "
                           "in as override namespace using string bool async await let";
inline const char *kJs = "break case catch class const continue debugger default delete do else export extends finally for from function if "
                         "import in instanceof let new null return super switch this throw try typeof undefined var void while with yield async "
                         "await of true false interface type enum implements readonly as public private protected static";
inline const char *kQml = "property readonly signal alias required pragma component";
inline const char *kGo = "break case chan const continue default defer else fallthrough for func go goto if import interface map package range "
                         "return select struct switch type var nil true false";
inline const char *kRust = "as async await break const continue crate dyn else enum extern false fn for if impl in let loop match mod move mut "
                           "pub ref return self Self static struct super trait true type unsafe use where while";
inline const char *kSwift = "class struct enum protocol extension func var let if else guard switch case default for in while repeat return break "
                            "continue import true false nil self init deinit throws throw try catch public private internal static override";
inline const char *kPhp = "echo function public private protected namespace use class new return if else elseif foreach as while for null true "
                          "false array static self";
inline const char *kPy = "False None True and as assert async await break class continue def del elif else except finally for from global if "
                         "import in is lambda nonlocal not or pass raise return try while with yield match case self";
inline const char *kSh = "if then else elif fi for while until do done case esac function in return export local readonly declare unset shift "
                         "exit break continue source alias select time";
inline const char *kPs = "function param if else elseif foreach for while do switch return try catch finally throw begin process end in until";
inline const char *kDocker = "from run cmd copy add env arg workdir expose entrypoint user volume label healthcheck shell onbuild stopsignal as";
inline const char *kMake = "ifeq ifneq ifdef ifndef else endif include define endef export override";
inline const char *kSql = "select from where insert into values update set delete create table drop alter add index view join inner left right "
                          "outer on group by order having limit offset as and or not null is in like between distinct union all primary key "
                          "foreign references default exists case when then else end begin commit rollback transaction int integer text "
                          "varchar char boolean date timestamp asc desc count sum avg min max if";

// Commands that start most shell lines: a code block without a language
// that starts with one of them is shell
inline const char *kCommands = "sudo apt apt-get dnf flatpak snap cd ls cat echo git curl wget mkdir rm cp mv chmod chown systemctl journalctl "
                               "pip pip3 python python3 npm npx node yarn cargo make cmake gcc tar unzip ssh scp grep find sed awk export source "
                               "docker podman kubectl brew zirah ./configure nano vim less man which whoami uname df du free ps kill top";
} // namespace detail

// The language a code block names (```python), or a guess from its code
inline Lang lang(const QString &tagIn, const QString &code = QString())
{
    using namespace detail;
    const QString tag = tagIn.trimmed().toLower();
    Lang l;
    auto cl = [&](const char *a, const char *b = nullptr) {
        l.family = CLike;
        l.capsTypes = true;
        l.keywords = wordSet(a);
        if (b) l.keywords.unite(wordSet(b));
        l.name = QStringLiteral("c");
    };
    static const QStringList c{"c", "h", "cpp", "c++", "cc", "cxx", "hpp", "hh", "objc", "objective-c", "arduino", "ino", "cuda"};
    static const QStringList java{"java", "kotlin", "kt", "kts", "cs", "csharp", "c#", "scala", "dart", "groovy", "gradle"};
    static const QStringList js{"js", "javascript", "jsx", "mjs", "cjs", "ts", "typescript", "tsx", "node"};
    static const QStringList sh{"bash", "sh", "shell", "zsh", "ksh", "console", "shell-session", "shellsession", "terminal", "fish", "cmd", "bat"};
    if (c.contains(tag)) cl(kC);
    else if (java.contains(tag)) cl(kJava);
    else if (js.contains(tag)) { cl(kJs); l.backtick = true; }
    else if (tag == u"qml") { cl(kJs, kQml); l.backtick = true; }
    else if (tag == u"go" || tag == u"golang") { cl(kGo); l.backtick = true; }
    else if (tag == u"rust" || tag == u"rs") cl(kRust);
    else if (tag == u"swift") cl(kSwift);
    else if (tag == u"php") cl(kPhp);
    else if (QStringList{"python", "py", "python3", "py3", "ipython", "pycon", "gdscript"}.contains(tag)) {
        l.family = Python; l.keywords = wordSet(kPy); l.capsTypes = true; l.name = QStringLiteral("python");
    } else if (sh.contains(tag)) {
        l.family = Shell; l.keywords = wordSet(kSh); l.name = QStringLiteral("shell");
    } else if (QStringList{"powershell", "ps1", "pwsh", "ps"}.contains(tag)) {
        l.family = Shell; l.keywords = wordSet(kPs); l.caseless = true; l.name = QStringLiteral("shell");
    } else if (tag == u"dockerfile" || tag == u"docker" || tag == u"containerfile") {
        l.family = Shell; l.keywords = wordSet(kDocker).unite(wordSet(kSh)); l.caseless = true; l.name = QStringLiteral("shell");
    } else if (tag == u"makefile" || tag == u"make" || tag == u"mk") {
        l.family = Shell; l.keywords = wordSet(kMake).unite(wordSet(kSh)); l.name = QStringLiteral("shell");
    } else if (QStringList{"sql", "mysql", "postgresql", "postgres", "psql", "sqlite", "plsql", "tsql"}.contains(tag)) {
        l.family = Sql; l.keywords = wordSet(kSql); l.caseless = true; l.name = QStringLiteral("sql");
    } else if (tag == u"yaml" || tag == u"yml") {
        l.family = Yaml; l.keywords = wordSet("true false null yes no on off"); l.name = QStringLiteral("yaml");
    } else if (tag == u"json" || tag == u"jsonc" || tag == u"json5" || tag == u"geojson") {
        l.family = Json; l.keywords = wordSet("true false null"); l.name = QStringLiteral("json");
    } else if (QStringList{"html", "xml", "svg", "xhtml", "vue", "svelte", "plist", "xaml", "htm"}.contains(tag)) {
        l.family = Markup; l.name = QStringLiteral("markup");
    } else if (tag == u"css" || tag == u"scss" || tag == u"sass" || tag == u"less") {
        l.family = Css; l.keywords = wordSet("important inherit initial none auto"); l.name = QStringLiteral("css");
    } else if (QStringList{"ini", "toml", "conf", "cfg", "config", "properties", "desktop", "systemd", "service", "env", "dotenv"}.contains(tag)) {
        l.family = Ini; l.keywords = wordSet("true false yes no on off"); l.name = QStringLiteral("ini");
    } else if (tag == u"diff" || tag == u"patch" || tag == u"udiff") {
        l.family = Diff; l.name = QStringLiteral("diff");
    } else if (tag.isEmpty() || tag == u"text" || tag == u"plaintext" || tag == u"txt") {
        // No language named: a guess from how it starts
        const QString first = code.trimmed().section(u'\n', 0, 0).trimmed();
        QString word = first.section(u' ', 0, 0);
        if (word == u"$") word = first.section(u' ', 1, 1);
        if (tag.isEmpty() && (first.startsWith(u'<')))
            return lang(QStringLiteral("xml"));
        if (tag.isEmpty() && (first.startsWith(u'{') || first.startsWith(u'[')) && code.contains(QLatin1String("\":")))
            return lang(QStringLiteral("json"));
        if (tag.isEmpty() && (first.startsWith(QLatin1String("$ ")) || first.startsWith(QLatin1String("#!/")) || wordSet(kCommands).contains(word)))
            return lang(QStringLiteral("bash"));
        if (tag.isEmpty() && (first.startsWith(QLatin1String("def ")) || first.startsWith(QLatin1String("import ")) || first.startsWith(QLatin1String("from "))))
            return lang(QStringLiteral("python"));
        if (tag.isEmpty() && (first.startsWith(QLatin1String("#include")) || first.startsWith(QLatin1String("int main"))))
            return lang(QStringLiteral("cpp"));
        l.name = QStringLiteral("plain");
    } else {
        // A language Zirah doesn't know: strings and numbers, // and # comments left alone
        l.name = QStringLiteral("plain");
    }
    return l;
}

namespace detail {
inline bool wordStart(QChar c) { return c.isLetter() || c == u'_'; }
inline bool wordChar(QChar c) { return c.isLetterOrNumber() || c == u'_'; }
inline bool shellWordChar(QChar c) { return c.isLetterOrNumber() || c == u'_' || c == u'-' || c == u'.' || c == u'/' || c == u'+'; }

// The end of a string that starts at i (its quote), or -1 when the line ends first
inline int stringEnd(const QString &s, int i, QChar q, bool escapes = true)
{
    for (int j = i + 1; j < s.size(); ++j) {
        if (escapes && s.at(j) == u'\\') { ++j; continue; }
        if (s.at(j) == q) return j + 1;
    }
    return -1;
}
inline int skipSpaces(const QString &s, int i)
{
    while (i < s.size() && s.at(i).isSpace()) ++i;
    return i;
}
} // namespace detail

// One line's colours. in: what the line before left open; *out: what this one leaves
inline QList<Span> colour(const Lang &l, const QString &s, int in, int *out)
{
    using namespace detail;
    QList<Span> spans;
    const int n = int(s.size());
    int i = 0, state = in;
    auto add = [&](int a, int b, Kind k) { if (b > a) spans.append({a, b - a, k}); };
    auto close = [&](const QString &mark, Kind k, int keep) {
        const int e = int(s.indexOf(mark, i));
        if (e < 0) { add(i, n, k); state = keep; i = n; return; }
        add(i, e + int(mark.size()), k);
        i = e + int(mark.size());
        state = Normal;
    };
    // What the line before left open
    if (state == InBlockComment) close(QStringLiteral("*/"), Comment, InBlockComment);
    else if (state == InTripleDouble) close(QStringLiteral("\"\"\""), String, InTripleDouble);
    else if (state == InTripleSingle) close(QStringLiteral("'''"), String, InTripleSingle);
    else if (state == InMarkupComment) close(QStringLiteral("-->"), Comment, InMarkupComment);
    else if (state == InBacktick) {
        const int e = stringEnd(s, i - 1, u'`');
        if (e < 0) { add(0, n, String); *out = InBacktick; return spans; }
        add(0, e, String);
        i = e;
        state = Normal;
    } else state = Normal;

    if (l.family == Diff) {
        if (s.startsWith(QLatin1String("+++")) || s.startsWith(QLatin1String("---")) || s.startsWith(QLatin1String("diff ")) || s.startsWith(QLatin1String("index ")))
            add(0, n, Comment);
        else if (s.startsWith(QLatin1String("@@"))) add(0, n, Keyword);
        else if (s.startsWith(u'+')) add(0, n, String);
        else if (s.startsWith(u'-')) add(0, n, Number);
        *out = Normal;
        return spans;
    }
    if (l.family == Ini) {
        const int a = skipSpaces(s, 0);
        if (a < n && (s.at(a) == u'#' || s.at(a) == u';')) { add(a, n, Comment); *out = Normal; return spans; }
        if (a < n && s.at(a) == u'[') { add(a, n, Keyword); *out = Normal; return spans; }
        const int eq = int(s.indexOf(u'='));
        if (eq > a) { add(a, eq, Type); i = eq + 1; }
    }
    if (l.family == Markup) {
        while (i < n) {
            if (s.mid(i, 4) == QLatin1String("<!--")) { close(QStringLiteral("-->"), Comment, InMarkupComment); continue; }
            if (s.at(i) == u'<') {
                int j = i + 1;
                if (j < n && (s.at(j) == u'/' || s.at(j) == u'?' || s.at(j) == u'!')) ++j;
                const int t = j;
                while (j < n && (wordChar(s.at(j)) || s.at(j) == u'-' || s.at(j) == u':' || s.at(j) == u'.')) ++j;
                add(t, j, Keyword);
                // Its attributes and their values, to the tag's end
                while (j < n && s.at(j) != u'>') {
                    if (s.at(j) == u'"' || s.at(j) == u'\'') {
                        const int e = stringEnd(s, j, s.at(j), false);
                        const int stop = e < 0 ? n : e;
                        add(j, stop, String);
                        j = stop;
                    } else if (wordStart(s.at(j))) {
                        const int a = j;
                        while (j < n && (wordChar(s.at(j)) || s.at(j) == u'-' || s.at(j) == u':')) ++j;
                        add(a, j, Type);
                    } else ++j;
                }
                i = j + 1;
                continue;
            }
            if (s.at(i) == u'&') {
                const int e = int(s.indexOf(u';', i));
                if (e > i && e - i < 10) { add(i, e + 1, Number); i = e + 1; continue; }
            }
            ++i;
        }
        *out = state;
        return spans;
    }

    // C's #include and #define
    if (l.family == CLike && state == Normal) {
        const int a = skipSpaces(s, i);
        if (a < n && s.at(a) == u'#') {
            int j = a + 1;
            while (j < n && wordChar(s.at(j))) ++j;
            add(a, j, Keyword);
            i = j;
        }
    }
    const bool shell = l.family == Shell;
    bool command = true;   // shell: the next word is a command's name
    if (shell) {
        const int a = skipSpaces(s, i);
        if (s.mid(a, 2) == QLatin1String("$ ") || s.mid(a, 2) == QLatin1String("> ")) { add(a, a + 1, Comment); i = a + 2; }
    }
    while (i < n) {
        const QChar c = s.at(i);
        const QChar next = i + 1 < n ? s.at(i + 1) : QChar();
        // Comments
        if ((l.family == CLike || l.family == Css || l.family == Sql) && c == u'/' && next == u'*') {
            close(QStringLiteral("*/"), Comment, InBlockComment);
            continue;
        }
        if (l.family == CLike && c == u'/' && next == u'/') { add(i, n, Comment); break; }
        if (l.family == Sql && c == u'-' && next == u'-') { add(i, n, Comment); break; }
        if ((l.family == Python || l.family == Yaml || l.family == Ini || shell) && c == u'#'
            && (!shell || i == 0 || s.at(i - 1).isSpace())) {
            add(i, n, Comment);
            break;
        }
        // Strings
        if (l.family == Python && (s.mid(i, 3) == QLatin1String("\"\"\"") || s.mid(i, 3) == QLatin1String("'''"))) {
            const QString mark = s.mid(i, 3);
            const int e = int(s.indexOf(mark, i + 3));
            if (e < 0) { add(i, n, String); state = mark.at(0) == u'"' ? InTripleDouble : InTripleSingle; break; }
            add(i, e + 3, String);
            i = e + 3;
            continue;
        }
        if (l.backtick && c == u'`') {
            const int e = stringEnd(s, i, u'`');
            if (e < 0) { add(i, n, String); state = InBacktick; break; }
            add(i, e, String);
            i = e;
            continue;
        }
        if (c == u'"' || (c == u'\'' && l.family != Plain)) {
            const int e = stringEnd(s, i, c, !(shell && c == u'\''));
            if (e < 0 && c == u'\'') { ++i; continue; }   // an apostrophe, or a Rust lifetime
            const int stop = e < 0 ? n : e;
            // A JSON or YAML key, before its colon
            const int after = skipSpaces(s, stop);
            const bool key = (l.family == Json || l.family == Yaml) && after < n && s.at(after) == u':';
            add(i, stop, key ? Type : String);
            i = stop;
            command = false;
            continue;
        }
        // Shell variables: $HOME, ${name}, $(…)'s opening
        if (shell && c == u'$') {
            int j = i + 1;
            if (j < n && s.at(j) == u'{') {
                const int e = int(s.indexOf(u'}', j));
                j = e < 0 ? n : e + 1;
            } else if (j < n && s.at(j) == u'(') {
                ++i;
                command = true;
                continue;
            } else if (j < n && QStringLiteral("?#@$!*-").contains(s.at(j))) {
                ++j;
            } else
                while (j < n && wordChar(s.at(j))) ++j;
            add(i, j, Type);
            i = j;
            command = false;
            continue;
        }
        // Numbers (and CSS's #colours)
        if ((c.isDigit() && (i == 0 || !wordChar(s.at(i - 1))))
            || (l.family == Css && c == u'#' && next.isLetterOrNumber())) {
            int j = i + 1;
            while (j < n && (s.at(j).isLetterOrNumber() || s.at(j) == u'.' || s.at(j) == u'_' || s.at(j) == u'%')) ++j;
            if (!(shell && command)) add(i, j, Number);
            i = j;
            command = false;
            continue;
        }
        // Words
        if (wordStart(c) || (shell && command && (c == u'.' || c == u'/'))) {
            int j = i + 1;
            while (j < n && (shell ? shellWordChar(s.at(j)) : wordChar(s.at(j)))) ++j;
            const QString w = s.mid(i, j - i);
            const bool kw = l.caseless ? l.keywords.contains(w.toLower()) : l.keywords.contains(w);
            const int after = skipSpaces(s, j);
            if (kw && (!shell || command || w == u"in")) {
                add(i, j, Keyword);
                // if, then, do, RUN…: a command comes next; for x in, export X=1: a name
                static const QSet<QString> leads = wordSet("if then else elif do while until time run cmd entrypoint");
                if (shell) command = leads.contains(w.toLower());
            } else if (shell && command) {
                add(i, j, Func);
                command = w == u"sudo" || w == u"env" || w == u"time" || w == u"nohup" || w == u"exec";
            } else if (l.family == Yaml && after < n && s.at(after) == u':' && (s.left(i).trimmed().isEmpty() || s.left(i).trimmed() == u"-")) {
                add(i, j, Type);
            } else if (l.family == Css && after < n && s.at(after) == u':' && s.contains(u';')) {
                add(i, j, Type);
            } else if ((l.family == CLike || l.family == Python) && after < n && s.at(after) == u'(') {
                add(i, j, Func);
            } else if (l.capsTypes && w.at(0).isUpper() && w.size() > 1 && w != w.toUpper()) {
                add(i, j, Type);
            }
            i = j;
            continue;
        }
        if (shell && (c == u'|' || c == u';' || c == u'&' || c == u'(' || c == u'`')) command = true;
        else if (shell && !c.isSpace()) command = false;
        ++i;
    }
    *out = state;
    return spans;
}

} // namespace codetokens
