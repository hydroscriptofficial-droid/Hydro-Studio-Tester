#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include <chrono>
#include <thread>
#include <ctime>
#include <filesystem>
#include "terminal_canvas.hpp"
#include "hydro_draw.hpp"

namespace hydro {

struct Null {};
struct Collection;
struct Object;
using CollectionPtr = std::shared_ptr<Collection>;
using ObjectPtr = std::shared_ptr<Object>;
using Value = std::variant<Null, double, std::string, bool, CollectionPtr, ObjectPtr>;

struct Collection {
    enum class Kind { List, Tuple, Map, Set } kind;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> entries;
};

static std::string valueType(const Value& v) {
    if (std::holds_alternative<Null>(v)) return "null";
    if (std::holds_alternative<double>(v)) return "number";
    if (std::holds_alternative<std::string>(v)) return "string";
    if (std::holds_alternative<bool>(v)) return "boolean";
    if (std::holds_alternative<ObjectPtr>(v)) return "object";
    auto p = std::get<CollectionPtr>(v);
    if (!p) return "null";
    switch (p->kind) {
        case Collection::Kind::List: return "list";
        case Collection::Kind::Tuple: return "tuple";
        case Collection::Kind::Map: return "map";
        case Collection::Kind::Set: return "set";
    }
    return "collection";
}

static std::string stringify(const Value& v) {
    if (std::holds_alternative<Null>(v)) return "null";

    if (auto p = std::get_if<double>(&v)) {
        if (!std::isfinite(*p))
            return std::isnan(*p) ? "NaN" :
                   (*p > 0 ? "Infinity" : "-Infinity");

        std::ostringstream out;
        out << std::setprecision(15) << *p;
        std::string s = out.str();

        if (s.find('.') != std::string::npos &&
            s.find_first_of("eE") == std::string::npos) {
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
        }
        return s;
    }

    if (auto p = std::get_if<std::string>(&v)) return *p;
    if (auto p = std::get_if<bool>(&v)) return *p ? "true" : "false";

    if (std::holds_alternative<ObjectPtr>(v)) {
        auto object = std::get<ObjectPtr>(v);
        return object ? "<object>" : "null";
    }
    auto c = std::get<CollectionPtr>(v);
    if (!c) return "null";

    std::string out;
    if (c->kind == Collection::Kind::List) out = "[";
    else if (c->kind == Collection::Kind::Tuple) out = "(";
    else if (c->kind == Collection::Kind::Set) out = "set{";
    else out = "map{";

    if (c->kind == Collection::Kind::Map) {
        for (size_t i = 0; i < c->entries.size(); ++i) {
            if (i) out += ", ";
            out += c->entries[i].first + ": " +
                   stringify(c->entries[i].second);
        }
        return out + "}";
    }

    for (size_t i = 0; i < c->items.size(); ++i) {
        if (i) out += ", ";
        out += stringify(c->items[i]);
    }

    if (c->kind == Collection::Kind::List) return out + "]";
    if (c->kind == Collection::Kind::Tuple)
        return out + (c->items.size() == 1 ? ",)" : ")");
    return out + "}";
}

static bool truthy(const Value& v) {
    if (std::holds_alternative<Null>(v)) return false;
    if (auto p = std::get_if<bool>(&v)) return *p;
    if (auto p = std::get_if<double>(&v))
        return *p != 0.0 && !std::isnan(*p);
    if (auto p = std::get_if<std::string>(&v)) return !p->empty();
    if (std::holds_alternative<ObjectPtr>(v))
        return static_cast<bool>(std::get<ObjectPtr>(v));
    auto c = std::get<CollectionPtr>(v);
    return c && (!c->items.empty() || !c->entries.empty());
}

static double number(
    const Value& v,
    int line,
    const std::string& context
) {
    if (auto p = std::get_if<double>(&v)) return *p;
    if (auto p = std::get_if<bool>(&v)) return *p ? 1.0 : 0.0;

    if (auto p = std::get_if<std::string>(&v)) {
        try {
            size_t used = 0;
            double n = std::stod(*p, &used);
            if (used == p->size()) return n;
        } catch (...) {}
    }

    throw std::runtime_error(
        "Line " + std::to_string(line) +
        ": " + context + " requires a number"
    );
}

static bool isInteger(double x) {
    return std::isfinite(x) && std::floor(x) == x;
}

struct Token {
    enum class Kind {
        Identifier, Number, String, Symbol, Newline, End
    } kind;

    std::string text;
    double numeric = 0.0;
    int line = 1;
    int column = 1;
};

class Lexer {
public:
    explicit Lexer(const std::string& source) : source_(source) {}

    std::vector<Token> scan() {
        // Most source files produce substantially fewer tokens than bytes.
        // Reserving once avoids repeated vector growth during lexing.
        tokens_.reserve(source_.size() / 4 + 1);
        while (!atEnd()) {
            start_ = current_;
            startLine_ = line_;
            startColumn_ = column_;

            char c = advance();

            if (c == ' ' || c == '\t' || c == '\r') continue;
            if (c == '\n') {
                add(Token::Kind::Newline, "\\n");
                continue;
            }

            if (c == '/' && match('/')) {
                while (!atEnd() && peek() != '\n') advance();
                continue;
            }

            if (c == '#') {
                while (!atEnd() && peek() != '\n') advance();
                continue;
            }

            if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                identifier();
                continue;
            }

            if (std::isdigit(static_cast<unsigned char>(c)) ||
                (c == '.' &&
                 std::isdigit(static_cast<unsigned char>(peek())))) {
                numeric();
                continue;
            }

            if (c == '"' || c == '\'') {
                stringLiteral(c);
                continue;
            }

            switch (c) {
                case '=': add(Token::Kind::Symbol, match('=') ? "==" : "="); break;
                case '!': add(Token::Kind::Symbol, match('=') ? "!=" : "!"); break;
                case '<': add(Token::Kind::Symbol, match('=') ? "<=" : "<"); break;
                case '>': add(Token::Kind::Symbol, match('=') ? ">=" : ">"); break;
                case '&':
                    if (match('&')) add(Token::Kind::Symbol, "&&");
                    else error("Expected '&' after '&'");
                    break;
                case '|':
                    if (match('|')) add(Token::Kind::Symbol, "||");
                    else error("Expected '|' after '|'");
                    break;
                case '*':
                    add(Token::Kind::Symbol, match('*') ? "**" : "*");
                    break;
                case '+': case '-': case '/': case '%': case '^':
                case '(': case ')': case '{': case '}':
                case '[': case ']':
                case ',': case ';': case ':': case '.':
                    add(Token::Kind::Symbol, std::string(1, c));
                    break;
                default:
                    error(std::string("Unexpected character '") + c + "'");
            }
        }

        tokens_.push_back({
            Token::Kind::End, "", 0.0, line_, column_
        });
        return tokens_;
    }

private:
    const std::string& source_;
    std::vector<Token> tokens_;
    size_t start_ = 0;
    size_t current_ = 0;
    int line_ = 1;
    int column_ = 1;
    int startLine_ = 1;
    int startColumn_ = 1;

    bool atEnd() const {
        return current_ >= source_.size();
    }

    char peek() const {
        return atEnd() ? '\0' : source_[current_];
    }

    char peekNext() const {
        return current_ + 1 >= source_.size()
            ? '\0' : source_[current_ + 1];
    }

    char advance() {
        char c = source_[current_++];

        if (c == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }

        return c;
    }

    bool match(char c) {
        if (atEnd() || peek() != c) return false;
        advance();
        return true;
    }

    void add(Token::Kind kind, const std::string& text) {
        tokens_.push_back({
            kind, text, 0.0, startLine_, startColumn_
        });
    }

    [[noreturn]] void error(const std::string& message) const {
        throw std::runtime_error(
            "Line " + std::to_string(startLine_) + ": " + message
        );
    }

    void identifier() {
        while (std::isalnum(static_cast<unsigned char>(peek())) ||
               peek() == '_') {
            advance();
        }

        std::string name = source_.substr(start_, current_ - start_);

        if (name == "and") {
            add(Token::Kind::Symbol, "&&");
        } else if (name == "or") {
            add(Token::Kind::Symbol, "||");
        } else if (name == "not") {
            add(Token::Kind::Symbol, "!");
        } else {
            add(Token::Kind::Identifier, name);
        }
    }

    void numeric() {
        while (std::isdigit(static_cast<unsigned char>(peek()))) advance();

        if (peek() == '.' &&
            std::isdigit(static_cast<unsigned char>(peekNext()))) {
            advance();
            while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
        }

        if (peek() == 'e' || peek() == 'E') {
            size_t save = current_;
            advance();

            if (peek() == '+' || peek() == '-') advance();

            if (!std::isdigit(static_cast<unsigned char>(peek()))) {
                int consumed = static_cast<int>(current_ - save);
                current_ = save;
                column_ -= consumed;
            } else {
                while (std::isdigit(static_cast<unsigned char>(peek())))
                    advance();
            }
        }

        std::string s = source_.substr(start_, current_ - start_);

        try {
            tokens_.push_back({
                Token::Kind::Number,
                s,
                std::stod(s),
                startLine_,
                startColumn_
            });
        } catch (...) {
            error("Invalid number");
        }
    }

    void stringLiteral(char quote) {
        std::string value;

        while (!atEnd() && peek() != quote) {
            char c = advance();

            if (c == '\n') error("String cannot cross a line");

            if (c == '\\') {
                if (atEnd()) error("Unterminated escape sequence");

                char e = advance();

                switch (e) {
                    case 'n': value.push_back('\n'); break;
                    case 't': value.push_back('\t'); break;
                    case 'r': value.push_back('\r'); break;
                    case '\\': value.push_back('\\'); break;
                    case '"': value.push_back('"'); break;
                    case '\'': value.push_back('\''); break;
                    default: value.push_back(e);
                }
            } else {
                value.push_back(c);
            }
        }

        if (atEnd()) error("Unterminated string");

        advance();

        tokens_.push_back({
            Token::Kind::String,
            value,
            0.0,
            startLine_,
            startColumn_
        });
    }
};

struct Expr;
using ExprPtr = std::shared_ptr<Expr>;

struct Expr {
    enum class Kind {
        Literal, Variable, Unary, Binary, Assign,
        Call, ListLiteral, Index, IndexAssign,
        Member, MemberAssign, MemberCall, NewObject
    } kind;

    int line = 1;
    Value literal{Null{}};
    std::string text;
    ExprPtr left;
    ExprPtr right;
    std::vector<ExprPtr> args;
};

struct Stmt;
using StmtPtr = std::shared_ptr<Stmt>;

struct Stmt {
    enum class Kind {
        Expression, Variable, Delete, Function,
        Return, Break, Continue, If, While, For, Block,
        Try, Throw, Import, PackageImport, Class, TypeAlias
    } kind;

    int line = 1;
    std::string name;
    std::string typeName;
    std::string catchName;
    bool constant = false;
    ExprPtr expr;
    std::vector<std::string> params;
    std::vector<StmtPtr> body;
    std::vector<StmtPtr> elseBody;
};

class Parser {
public:
    explicit Parser(std::vector<Token> tokens)
        : tokens_(std::move(tokens)) {}

    std::vector<StmtPtr> parse() {
        std::vector<StmtPtr> out;
        out.reserve(tokens_.size() / 4 + 1);
        skipSeparators();
        bool executableSeen = false;

        while (!check(Token::Kind::End)) {
            auto item = statement();
            if (item->kind == Stmt::Kind::PackageImport) {
                if (executableSeen)
                    fail(previous(), "Official package imports must be at the top of the file");
            } else {
                executableSeen = true;
            }
            out.push_back(std::move(item));
            skipSeparators();
        }

        return out;
    }

private:
    std::vector<Token> tokens_;
    size_t current_ = 0;
    int blockDepth_ = 0;
    std::unordered_set<std::string> packageImports_;

    const Token& peek() const { return tokens_[current_]; }
    const Token& previous() const { return tokens_[current_ - 1]; }

    bool check(Token::Kind kind) const {
        return peek().kind == kind;
    }

    bool checkText(const std::string& s) const {
        const Token& token = peek();
        return (token.kind == Token::Kind::Identifier ||
                token.kind == Token::Kind::Symbol) && token.text == s;
    }

    bool matchText(const std::string& s) {
        if (!checkText(s)) return false;
        ++current_;
        return true;
    }

    bool matchKind(Token::Kind k) {
        if (!check(k)) return false;
        ++current_;
        return true;
    }

    const Token& consumeText(
        const std::string& s,
        const std::string& message
    ) {
        if (checkText(s)) return tokens_[current_++];
        fail(peek(), message);
    }

    const Token& consumeKind(
        Token::Kind k,
        const std::string& message
    ) {
        if (check(k)) return tokens_[current_++];
        fail(peek(), message);
    }

    [[noreturn]] void fail(
        const Token& t,
        const std::string& message
    ) const {
        throw std::runtime_error(
            "Line " + std::to_string(t.line) + ": " + message
        );
    }

    void skipNewlines() {
        while (matchKind(Token::Kind::Newline)) {}
    }

    void skipSeparators() {
        while (matchKind(Token::Kind::Newline) || matchText(";")) {}
    }

    void terminator() {
        if (matchText(";")) {
            skipSeparators();
            return;
        }

        if (matchKind(Token::Kind::Newline)) {
            skipSeparators();
            return;
        }

        if (checkText("}") || check(Token::Kind::End)) return;

        fail(peek(), "Expected end of statement");
    }

    StmtPtr statement() {
        if (matchText("export")) return statement();

        if (matchText("import")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->line = kw.line;
            if (matchText("pkg")) {
                if (blockDepth_ != 0)
                    fail(kw, "Official package imports must be at the top of the file");
                consumeText("official", "Expected 'official' after 'import pkg'");
                s->kind = Stmt::Kind::PackageImport;
                s->name = consumeKind(Token::Kind::String, "Expected official package name string").text;
                const auto open = s->name.find('(');
                const std::string base = s->name.substr(0, open);
                if (base.empty()) fail(kw, "Official package name cannot be empty");
                if (open != std::string::npos) {
                    if (s->name.back() != ')' || open + 2 > s->name.size())
                        fail(kw, "Invalid official package instance syntax");
                    const std::string instance = s->name.substr(open + 1, s->name.size() - open - 2);
                    if (instance.empty() || !std::all_of(instance.begin(), instance.end(), [](unsigned char c) {
                        return std::isalnum(c) || c == '_';
                    })) fail(kw, "Invalid official package instance name");
                }
                if (!packageImports_.insert(base).second)
                    fail(kw, "Duplicate official package import: " + base);
            } else {
                s->kind = Stmt::Kind::Import;
                s->name = consumeKind(Token::Kind::String, "Expected module path string after import").text;
            }
            terminator();
            return s;
        }

        if (matchText("type")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::TypeAlias;
            s->line = kw.line;
            s->name = consumeKind(Token::Kind::Identifier, "Expected type name").text;
            consumeText("=", "Expected '=' in type alias");
            s->typeName = consumeKind(Token::Kind::Identifier, "Expected base type name").text;
            terminator();
            return s;
        }

        if (matchText("class")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::Class;
            s->line = kw.line;
            s->name = consumeKind(Token::Kind::Identifier, "Expected class name").text;
            skipNewlines();
            s->body = block();
            return s;
        }

        if (matchText("try")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::Try;
            s->line = kw.line;
            skipNewlines();
            s->body = block();
            skipNewlines();
            consumeText("catch", "Expected catch after try block");
            if (matchText("(")) {
                s->catchName = consumeKind(Token::Kind::Identifier, "Expected catch variable").text;
                consumeText(")", "Expected ')' after catch variable");
            } else if (check(Token::Kind::Identifier)) {
                s->catchName = consumeKind(Token::Kind::Identifier, "Expected catch variable").text;
            } else {
                s->catchName = "error";
            }
            skipNewlines();
            s->elseBody = block();
            return s;
        }

        if (matchText("throw")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::Throw;
            s->line = kw.line;
            s->expr = expression();
            terminator();
            return s;
        }

        if (matchText("set")) {
            consumeText("output", "Expected output after set");
            consumeText("colors", "Expected colors");
            consumeText("(", "Expected '('");
            std::vector<ExprPtr> args;
            if (!matchText(")")) {
                do { args.push_back(expression()); }
                while (matchText(","));
                consumeText(")", "Expected ')'");
            }
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Kind::Call;
            e->text = "set_output_colors";
            e->args = std::move(args);
            auto st = std::make_shared<Stmt>();
            st->kind = Stmt::Kind::Expression;
            st->expr = e;
            return st;
        }

        if (matchText("let") || matchText("var") ||
            matchText("const")) {

            const Token kw = previous();
            auto s = std::make_shared<Stmt>();

            s->kind = Stmt::Kind::Variable;
            s->line = kw.line;
            s->constant = kw.text == "const";

            s->name = consumeKind(
                Token::Kind::Identifier,
                "Expected variable name"
            ).text;

            if (matchText(":")) {
                s->typeName = consumeKind(
                    Token::Kind::Identifier,
                    "Expected type name after ':'"
                ).text;
            }

            if (matchText("=")) {
                s->expr = expression();
            } else if (s->constant) {
                fail(peek(), "const requires an initial value");
            }

            terminator();
            return s;
        }

        if (matchText("delete") || matchText("del")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();

            s->kind = Stmt::Kind::Delete;
            s->line = kw.line;
            s->name = consumeKind(
                Token::Kind::Identifier,
                "Expected variable name after delete"
            ).text;

            terminator();
            return s;
        }

        if (matchText("fn") || matchText("function")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();

            s->kind = Stmt::Kind::Function;
            s->line = kw.line;

            s->name = consumeKind(
                Token::Kind::Identifier,
                "Expected function name"
            ).text;

            consumeText("(", "Expected '(' after function name");
            skipNewlines();

            if (!checkText(")")) {
                do {
                    s->params.push_back(
                        consumeKind(
                            Token::Kind::Identifier,
                            "Expected parameter name"
                        ).text
                    );
                } while (matchText(","));
            }

            consumeText(")", "Expected ')' after parameters");
            skipNewlines();

            s->body = block();
            return s;
        }

        if (matchText("break")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::Break;
            s->line = kw.line;
            terminator();
            return s;
        }

        if (matchText("continue")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::Continue;
            s->line = kw.line;
            terminator();
            return s;
        }

        if (matchText("return")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();

            s->kind = Stmt::Kind::Return;
            s->line = kw.line;

            if (!check(Token::Kind::Newline) &&
                !checkText(";") &&
                !checkText("}") &&
                !check(Token::Kind::End)) {
                s->expr = expression();
            }

            terminator();
            return s;
        }

        if (matchText("if")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();

            s->kind = Stmt::Kind::If;
            s->line = kw.line;

            bool paren = matchText("(");
            s->expr = expression();

            if (paren) consumeText(")", "Expected ')' after condition");

            skipNewlines();
            s->body = block();
            skipNewlines();

            if (matchText("else")) {
                skipNewlines();

                if (matchText("if")) {
                    --current_;
                    s->elseBody.push_back(statement());
                } else {
                    s->elseBody = block();
                }
            }

            return s;
        }

        if (matchText("for")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::For;
            s->line = kw.line;
            s->name = consumeKind(
                Token::Kind::Identifier,
                "Expected loop variable after for"
            ).text;
            consumeText("in", "Expected 'in' after loop variable");
            s->expr = expression();
            skipNewlines();
            s->body = block();
            return s;
        }

        if (matchText("while")) {
            const Token kw = previous();
            auto s = std::make_shared<Stmt>();

            s->kind = Stmt::Kind::While;
            s->line = kw.line;

            bool paren = matchText("(");
            s->expr = expression();

            if (paren) consumeText(")", "Expected ')' after condition");

            skipNewlines();
            s->body = block();
            return s;
        }

        if (checkText("{")) {
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Kind::Block;
            s->line = peek().line;
            s->body = block();
            return s;
        }

        auto s = std::make_shared<Stmt>();
        s->kind = Stmt::Kind::Expression;
        s->line = peek().line;
        s->expr = expression();
        terminator();

        return s;
    }

    std::vector<StmtPtr> block() {
        consumeText("{", "Expected '{' to begin block");
        ++blockDepth_;
        skipSeparators();

        std::vector<StmtPtr> out;

        while (!checkText("}") && !check(Token::Kind::End)) {
            out.push_back(statement());
            skipSeparators();
        }

        consumeText("}", "Expected '}' after block");
        --blockDepth_;
        return out;
    }

    ExprPtr make(
        Expr::Kind kind,
        int line,
        const std::string& text = ""
    ) {
        auto e = std::make_shared<Expr>();
        e->kind = kind;
        e->line = line;
        e->text = text;
        return e;
    }

    ExprPtr expression() { return assignment(); }

    ExprPtr assignment() {
        ExprPtr e = logicalOr();

        if (matchText("=")) {
            Token op = previous();
            ExprPtr value = assignment();

            if (e->kind == Expr::Kind::Variable) {
                auto a = make(Expr::Kind::Assign, op.line, e->text);
                a->right = value;
                return a;
            }

            if (e->kind == Expr::Kind::Index) {
                auto a = make(Expr::Kind::IndexAssign, op.line);
                a->left = e;
                a->right = value;
                return a;
            }

            if (e->kind == Expr::Kind::Member) {
                auto a = make(Expr::Kind::MemberAssign, op.line, e->text);
                a->left = e->left;
                a->right = value;
                return a;
            }

            fail(op, "Invalid assignment target");
        }

        return e;
    }

    ExprPtr logicalOr() {
        ExprPtr e = logicalAnd();

        while (matchText("||")) {
            Token op = previous();
            auto b = make(Expr::Kind::Binary, op.line, op.text);
            b->left = e;
            b->right = logicalAnd();
            e = b;
        }

        return e;
    }

    ExprPtr logicalAnd() {
        ExprPtr e = equality();

        while (matchText("&&")) {
            Token op = previous();
            auto b = make(Expr::Kind::Binary, op.line, op.text);
            b->left = e;
            b->right = equality();
            e = b;
        }

        return e;
    }

    ExprPtr equality() {
        ExprPtr e = comparison();

        while (matchText("==") || matchText("!=")) {
            Token op = previous();
            auto b = make(Expr::Kind::Binary, op.line, op.text);
            b->left = e;
            b->right = comparison();
            e = b;
        }

        return e;
    }

    ExprPtr comparison() {
        ExprPtr e = term();

        while (matchText(">") || matchText(">=") ||
               matchText("<") || matchText("<=")) {
            Token op = previous();
            auto b = make(Expr::Kind::Binary, op.line, op.text);
            b->left = e;
            b->right = term();
            e = b;
        }

        return e;
    }

    ExprPtr term() {
        ExprPtr e = factor();

        while (matchText("+") || matchText("-")) {
            Token op = previous();
            auto b = make(Expr::Kind::Binary, op.line, op.text);
            b->left = e;
            b->right = factor();
            e = b;
        }

        return e;
    }

    ExprPtr factor() {
        ExprPtr e = unary();

        while (matchText("*") || matchText("/") || matchText("%")) {
            Token op = previous();
            auto b = make(Expr::Kind::Binary, op.line, op.text);
            b->left = e;
            b->right = unary();
            e = b;
        }

        return e;
    }

    ExprPtr power() {
        ExprPtr e = call();

        if (matchText("^") || matchText("**")) {
            Token op = previous();
            auto b = make(Expr::Kind::Binary, op.line, op.text);
            b->left = e;
            b->right = unary();
            return b;
        }

        return e;
    }

    ExprPtr unary() {
        if (matchText("!") || matchText("-") || matchText("+")) {
            Token op = previous();
            auto e = make(Expr::Kind::Unary, op.line, op.text);
            e->right = unary();
            return e;
        }

        return power();
    }

    ExprPtr call() {
        ExprPtr e = primary();

        while (true) {
            if (matchText(".")) {
                Token dot = previous();
                const Token member = consumeKind(Token::Kind::Identifier, "Expected property or method name after '.'");
                auto m = make(Expr::Kind::Member, dot.line, member.text);
                m->left = e;
                e = m;
                continue;
            }

            if (matchText("(")) {
                Token open = previous();
                ExprPtr c;
                if (e->kind == Expr::Kind::Variable)
                    c = make(Expr::Kind::Call, open.line, e->text);
                else if (e->kind == Expr::Kind::Member) {
                    c = make(Expr::Kind::MemberCall, open.line, e->text);
                    c->left = e->left;
                } else {
                    fail(open, "Only named functions or object methods can be called");
                }
                skipNewlines();

                if (!checkText(")")) {
                    do {
                        c->args.push_back(expression());
                        skipNewlines();
                    } while (matchText(","));
                }

                consumeText(")", "Expected ')' after arguments");
                e = c;
                continue;
            }

            if (matchText("[")) {
                Token open = previous();
                auto index = make(Expr::Kind::Index, open.line);
                index->left = e;
                index->right = expression();
                consumeText("]", "Expected ']' after index");
                e = index;
                continue;
            }

            break;
        }

        return e;
    }

    ExprPtr primary() {
        if (matchText("new")) {
            const Token kw = previous();
            const Token cls = consumeKind(Token::Kind::Identifier, "Expected class name after new");
            auto e = make(Expr::Kind::NewObject, kw.line, cls.text);
            if (matchText("(")) {
                skipNewlines();
                if (!checkText(")")) {
                    do {
                        e->args.push_back(expression());
                        skipNewlines();
                    } while (matchText(","));
                }
                consumeText(")", "Expected ')' after constructor arguments");
            }
            return e;
        }

        if (matchKind(Token::Kind::Number)) {
            auto e = make(Expr::Kind::Literal, previous().line);
            e->literal = previous().numeric;
            return e;
        }

        if (matchKind(Token::Kind::String)) {
            auto e = make(Expr::Kind::Literal, previous().line);
            e->literal = previous().text;
            return e;
        }

        if (matchText("true") || matchText("false")) {
            auto e = make(Expr::Kind::Literal, previous().line);
            e->literal = previous().text == "true";
            return e;
        }

        if (matchText("null")) {
            auto e = make(Expr::Kind::Literal, previous().line);
            e->literal = Null{};
            return e;
        }

        if (matchKind(Token::Kind::Identifier)) {
            return make(
                Expr::Kind::Variable,
                previous().line,
                previous().text
            );
        }

        if (matchText("[")) {
            auto e = make(Expr::Kind::ListLiteral, previous().line);
            skipNewlines();

            if (!checkText("]")) {
                do {
                    e->args.push_back(expression());
                    skipNewlines();
                } while (matchText(","));
            }

            consumeText("]", "Expected ']' after list items");
            return e;
        }

        if (matchText("(")) {
            ExprPtr e = expression();
            consumeText(")", "Expected ')' after expression");
            return e;
        }

        fail(peek(), "Expected an expression");
    }
};

struct Variable {
    Value value;
    bool constant = false;
    std::string typeName;
};

struct Function {
    std::vector<std::string> params;
    std::vector<StmtPtr> body;
};

struct Object {
    std::string className;
    std::unordered_map<std::string, Value> fields;
    std::unordered_map<std::string, std::string> fieldTypes;
    std::unordered_map<std::string, Function> methods;
};

struct ClassDef {
    std::vector<StmtPtr> body;
};

struct UserThrowSignal : std::runtime_error {
    Value value;
    explicit UserThrowSignal(Value thrown)
        : std::runtime_error(stringify(thrown)), value(std::move(thrown)) {}
};

struct ReturnSignal {
    Value value;
};

struct BreakSignal : std::runtime_error {
    explicit BreakSignal(int line)
        : std::runtime_error(
            "Line " + std::to_string(line) +
            ": break used outside a loop"
        ) {}
};

struct ContinueSignal : std::runtime_error {
    explicit ContinueSignal(int line)
        : std::runtime_error(
            "Line " + std::to_string(line) +
            ": continue used outside a loop"
        ) {}
};

class Interpreter {
public:
    Interpreter() {
        scopes_.emplace_back();
    }

    void run(const std::vector<StmtPtr>& statements) {
        for (const auto& s : statements) execute(s);
    }

    void listVariables() const {
        std::cout << "Variables:\n";

        for (const auto& [name, var] : scopes_.front()) {
            std::cout << "  " << name << " = "
                      << stringify(var.value)
                      << (var.constant ? " (const)" : "")
                      << "\n";
        }
    }

    void reset() {
        scopes_.clear();
        scopes_.emplace_back();
        functions_.clear();
        classes_.clear();
        typeAliases_.clear();
        loadedModules_.clear();
        activeModules_.clear();
        officialPackages_.clear();
    }

    void executePath(const std::string& requestedPath) {
        namespace fs = std::filesystem;
        fs::path path(requestedPath);
        if (path.is_relative() && !currentDirectory_.empty())
            path = fs::path(currentDirectory_) / path;
        std::error_code ec;
        fs::path absolute = fs::absolute(path, ec);
        if (ec) absolute = path;
        absolute = absolute.lexically_normal();
        const std::string key = absolute.string();
        if (loadedModules_.count(key)) return;
        if (activeModules_.count(key))
            throw std::runtime_error("Circular module import: " + key);
        std::ifstream file(absolute, std::ios::binary);
        if (!file) throw std::runtime_error("Cannot open file: " + key);
        constexpr std::streamoff kMaxSourceBytes = 4 * 1024 * 1024;
        file.seekg(0, std::ios::end);
        const std::streamoff fileSize = file.tellg();
        if (fileSize < 0)
            throw std::runtime_error("Cannot determine source size: " + key);
        if (fileSize > kMaxSourceBytes)
            throw std::runtime_error("Module exceeds 4 MB source limit: " + key);
        std::string source(static_cast<size_t>(fileSize), '\0');
        file.seekg(0, std::ios::beg);
        if (!source.empty() && !file.read(source.data(), static_cast<std::streamsize>(source.size())))
            throw std::runtime_error("Failed to read source file: " + key);
        const std::string previousDirectory = currentDirectory_;
        currentDirectory_ = absolute.parent_path().string();
        activeModules_.insert(key);
        try {
            Lexer lexer(source);
            Parser parser(lexer.scan());
            run(parser.parse());
            activeModules_.erase(key);
            loadedModules_.insert(key);
            currentDirectory_ = previousDirectory;
        } catch (...) {
            activeModules_.erase(key);
            currentDirectory_ = previousDirectory;
            throw;
        }
    }

private:
    std::vector<std::unordered_map<std::string, Variable>> scopes_;
    std::unordered_map<std::string, Function> functions_;
    std::unordered_map<std::string, ClassDef> classes_;
    std::unordered_map<std::string, std::string> typeAliases_;
    std::unordered_set<std::string> loadedModules_;
    std::unordered_set<std::string> activeModules_;
    std::unordered_set<std::string> officialPackages_;
    std::string currentDirectory_;

    [[noreturn]] void runtimeError(
        int line,
        const std::string& msg
    ) const {
        throw std::runtime_error(
            "Line " + std::to_string(line) + ": " + msg
        );
    }

    Value get(const std::string& name, int line) const {
        if (name == "pi") return 3.14159265358979323846;
        if (name == "e") return 2.71828182845904523536;

        // The common top-level execution path has exactly one scope.
        // Avoid reverse-iterator setup and repeated scope checks there.
        if (scopes_.size() == 1) {
            const auto f = scopes_.front().find(name);
            if (f != scopes_.front().end()) return f->second.value;
        } else {
            for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
                auto f = it->find(name);
                if (f != it->end()) return f->second.value;
            }
        }

        runtimeError(line, "Undefined variable '" + name + "'");
    }

    std::string resolveType(std::string typeName, int line) const {
        std::unordered_set<std::string> seen;
        while (typeAliases_.count(typeName)) {
            if (!seen.insert(typeName).second)
                runtimeError(line, "Circular type alias involving '" + typeName + "'");
            typeName = typeAliases_.at(typeName);
        }
        return typeName;
    }

    bool valueMatchesType(const Value& value, const std::string& declared, int line) const {
        if (declared.empty() || declared == "any") return true;
        const std::string t = resolveType(declared, line);
        if (t == "number") return std::holds_alternative<double>(value);
        if (t == "integer" || t == "int") {
            const auto* n = std::get_if<double>(&value);
            return n && isInteger(*n);
        }
        if (t == "string") return std::holds_alternative<std::string>(value);
        if (t == "boolean" || t == "bool") return std::holds_alternative<bool>(value);
        if (t == "null") return std::holds_alternative<Null>(value);
        if (t == "list" || t == "tuple" || t == "set" || t == "map") {
            const auto* c = std::get_if<CollectionPtr>(&value);
            if (!c || !*c) return false;
            const std::string actual = valueType(value);
            return actual == t;
        }
        if (t == "collection") return std::holds_alternative<CollectionPtr>(value);
        if (t == "object") return std::holds_alternative<ObjectPtr>(value);
        if (classes_.count(t)) {
            const auto* o = std::get_if<ObjectPtr>(&value);
            return o && *o && (*o)->className == t;
        }
        runtimeError(line, "Unknown type '" + declared + "'");
    }

    void declare(
        const std::string& name,
        const Value& value,
        bool constant,
        int line,
        const std::string& declaredType = ""
    ) {
        if (!declaredType.empty() && !valueMatchesType(value, declaredType, line))
            runtimeError(line, "Type mismatch: variable '" + name + "' requires " + declaredType + ", got " + valueType(value));
        if (scopes_.back().count(name)) {
            runtimeError(
                line,
                "Variable '" + name + "' already exists in this scope"
            );
        }

        scopes_.back().emplace(name, Variable{value, constant, declaredType});
    }

    void assign(
        const std::string& name,
        const Value& value,
        int line
    ) {
        if (scopes_.size() == 1) {
            auto f = scopes_.front().find(name);
            if (f != scopes_.front().end()) {
                if (f->second.constant) {
                    runtimeError(line, "Cannot change const variable '" + name + "'");
                }
                if (!f->second.typeName.empty() &&
                    !valueMatchesType(value, f->second.typeName, line)) {
                    runtimeError(line, "Type mismatch: variable '" + name + "' requires " + f->second.typeName + ", got " + valueType(value));
                }
                f->second.value = value;
                return;
            }
        } else {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto f = it->find(name);

            if (f != it->end()) {
                if (f->second.constant) {
                    runtimeError(
                        line,
                        "Cannot change const variable '" + name + "'"
                    );
                }

                if (!f->second.typeName.empty() &&
                    !valueMatchesType(value, f->second.typeName, line)) {
                    runtimeError(line, "Type mismatch: variable '" + name + "' requires " + f->second.typeName + ", got " + valueType(value));
                }
                f->second.value = value;
                return;
            }
        }
        }

        runtimeError(
            line,
            "Cannot assign undeclared variable '" + name +
            "'; declare it with let or var first"
        );
    }

    CollectionPtr collection(
        const Value& v, int line, const std::string& operation
    ) {
        auto p = std::get_if<CollectionPtr>(&v);
        if (!p || !*p)
            runtimeError(line, operation + " requires a collection");
        return *p;
    }

    bool sameValue(const Value& a, const Value& b) const {
        if (std::holds_alternative<ObjectPtr>(a) && std::holds_alternative<ObjectPtr>(b))
            return std::get<ObjectPtr>(a) == std::get<ObjectPtr>(b);
        if (a.index() == b.index()) return stringify(a) == stringify(b);
        if ((std::holds_alternative<double>(a) ||
             std::holds_alternative<bool>(a)) &&
            (std::holds_alternative<double>(b) ||
             std::holds_alternative<bool>(b))) {
            return number(a, 1, "Comparison") ==
                   number(b, 1, "Comparison");
        }
        return false;
    }

    size_t checkedIndex(
        const Value& key, size_t size, int line
    ) {
        double n = number(key, line, "Collection index");
        if (!isInteger(n) || n < 0 ||
            n >= static_cast<double>(size)) {
            runtimeError(line, "Collection index out of range");
        }
        return static_cast<size_t>(n);
    }

    Value collectionGet(
        const Value& target, const Value& key, int line
    ) {
        auto c = collection(target, line, "Indexing");

        if (c->kind == Collection::Kind::Map) {
            std::string k = stringify(key);
            for (const auto& entry : c->entries)
                if (entry.first == k) return entry.second;
            runtimeError(line, "Map key not found: '" + k + "'");
        }

        if (c->kind == Collection::Kind::Set)
            runtimeError(line, "Set items are not indexed");

        return c->items[checkedIndex(key, c->items.size(), line)];
    }

    void collectionSet(
        const Value& target, const Value& key,
        const Value& value, int line
    ) {
        auto c = collection(target, line, "Indexed assignment");

        if (c->kind == Collection::Kind::Tuple ||
            c->kind == Collection::Kind::Set) {
            runtimeError(line, "This collection cannot be indexed for assignment");
        }

        if (c->kind == Collection::Kind::Map) {
            std::string k = stringify(key);
            for (auto& entry : c->entries) {
                if (entry.first == k) {
                    entry.second = value;
                    return;
                }
            }
            c->entries.emplace_back(k, value);
            return;
        }

        c->items[checkedIndex(key, c->items.size(), line)] = value;
    }

    Value memberGet(const Value& target, const std::string& member, int line) {
        const auto* object = std::get_if<ObjectPtr>(&target);
        if (!object || !*object) runtimeError(line, "Property access requires an object");
        auto it = (*object)->fields.find(member);
        if (it == (*object)->fields.end()) runtimeError(line, "Unknown object property '" + member + "'");
        return it->second;
    }

    void memberSet(const Value& target, const std::string& member, const Value& value, int line) {
        const auto* object = std::get_if<ObjectPtr>(&target);
        if (!object || !*object) runtimeError(line, "Property assignment requires an object");
        auto expected = (*object)->fieldTypes.find(member);
        if (expected != (*object)->fieldTypes.end() &&
            !valueMatchesType(value, expected->second, line)) {
            runtimeError(line, "Type mismatch: property '" + member +
                         "' requires " + expected->second + ", got " + valueType(value));
        }
        (*object)->fields[member] = value;
    }

    Value callMethod(const ObjectPtr& object, const std::string& method,
                     const std::vector<Value>& args, int line) {
        if (!object) runtimeError(line, "Cannot call a method on null object");
        auto it = object->methods.find(method);
        if (it == object->methods.end()) runtimeError(line, "Unknown object method '" + method + "'");
        std::vector<Value> withSelf;
        withSelf.reserve(args.size() + 1);
        withSelf.emplace_back(object);
        withSelf.insert(withSelf.end(), args.begin(), args.end());
        return invokeFunctionObject(it->second, method, withSelf, line);
    }

    Value instantiate(const std::string& className, const std::vector<Value>& args, int line) {
        auto found = classes_.find(className);
        if (found == classes_.end()) runtimeError(line, "Unknown class '" + className + "'");
        auto object = std::make_shared<Object>();
        object->className = className;
        scopes_.emplace_back();
        try {
            declare("self", object, true, line);
            for (const auto& member : found->second.body) {
                if (member->kind == Stmt::Kind::Variable) {
                    Value value = member->expr ? evaluate(member->expr) : Value(Null{});
                    declare(member->name, value, member->constant, member->line, member->typeName);
                    object->fields[member->name] = value;
                    if (!member->typeName.empty()) object->fieldTypes[member->name] = member->typeName;
                } else if (member->kind == Stmt::Kind::Function) {
                    object->methods[member->name] = Function{member->params, member->body};
                } else {
                    runtimeError(member->line, "Class bodies may contain only fields and methods");
                }
            }
        } catch (...) {
            scopes_.pop_back();
            throw;
        }
        scopes_.pop_back();
        auto init = object->methods.find("init");
        if (init != object->methods.end()) (void)callMethod(object, "init", args, line);
        else if (!args.empty()) runtimeError(line, "Class '" + className + "' has no init method and accepts no arguments");
        return object;
    }

    Value evaluate(const ExprPtr& e) {
        switch (e->kind) {
            case Expr::Kind::Literal:
                return e->literal;

            case Expr::Kind::Variable:
                return get(e->text, e->line);

            case Expr::Kind::Assign: {
                Value v = evaluate(e->right);
                assign(e->text, v, e->line);
                return v;
            }

            case Expr::Kind::Unary: {
                Value v = evaluate(e->right);

                if (e->text == "!") return !truthy(v);

                double n = number(v, e->line, "Unary operator");
                return e->text == "-" ? Value(-n) : Value(n);
            }

            case Expr::Kind::Binary:
                return binary(e);

            case Expr::Kind::Call: {
                std::vector<Value> args;
                args.reserve(e->args.size());

                for (const auto& a : e->args)
                    args.push_back(evaluate(a));

                return call(e->text, args, e->line);
            }

            case Expr::Kind::ListLiteral: {
                auto c = std::make_shared<Collection>();
                c->kind = Collection::Kind::List;
                c->items.reserve(e->args.size());
                for (const auto& item : e->args)
                    c->items.push_back(evaluate(item));
                return c;
            }

            case Expr::Kind::Index:
                return collectionGet(
                    evaluate(e->left), evaluate(e->right), e->line
                );

            case Expr::Kind::IndexAssign: {
                Value target = evaluate(e->left->left);
                Value key = evaluate(e->left->right);
                Value value = evaluate(e->right);
                collectionSet(target, key, value, e->line);
                return value;
            }

            case Expr::Kind::Member:
                return memberGet(evaluate(e->left), e->text, e->line);

            case Expr::Kind::MemberAssign: {
                Value target = evaluate(e->left);
                Value value = evaluate(e->right);
                memberSet(target, e->text, value, e->line);
                return value;
            }

            case Expr::Kind::MemberCall: {
                Value target = evaluate(e->left);
                const auto* object = std::get_if<ObjectPtr>(&target);
                if (!object || !*object) runtimeError(e->line, "Method call requires an object");
                std::vector<Value> args;
                args.reserve(e->args.size());
                for (const auto& arg : e->args) args.push_back(evaluate(arg));
                return callMethod(*object, e->text, args, e->line);
            }

            case Expr::Kind::NewObject: {
                std::vector<Value> args;
                args.reserve(e->args.size());
                for (const auto& arg : e->args) args.push_back(evaluate(arg));
                return instantiate(e->text, args, e->line);
            }
        }

        return Null{};
    }

    bool binaryEquality(
        const Value& a,
        const Value& b,
        int line
    ) {
        (void)line;

        if (std::holds_alternative<ObjectPtr>(a) && std::holds_alternative<ObjectPtr>(b))
            return std::get<ObjectPtr>(a) == std::get<ObjectPtr>(b);

        if (a.index() == b.index())
            return stringify(a) == stringify(b);

        if ((std::holds_alternative<double>(a) ||
             std::holds_alternative<bool>(a)) &&
            (std::holds_alternative<double>(b) ||
             std::holds_alternative<bool>(b))) {
            return number(a, 1, "Comparison") ==
                   number(b, 1, "Comparison");
        }

        return false;
    }

    Value binary(const ExprPtr& e) {
        Value a = evaluate(e->left);

        if (e->text == "&&") {
            return truthy(a)
                ? Value(truthy(evaluate(e->right)))
                : Value(false);
        }

        if (e->text == "||") {
            return truthy(a)
                ? Value(true)
                : Value(truthy(evaluate(e->right)));
        }

        Value b = evaluate(e->right);

        if (e->text == "+") {
            if (std::holds_alternative<std::string>(a) ||
                std::holds_alternative<std::string>(b)) {
                return stringify(a) + stringify(b);
            }

            return number(a, e->line, "Addition") +
                   number(b, e->line, "Addition");
        }

        if (e->text == "==")
            return binaryEquality(a, b, e->line);

        if (e->text == "!=")
            return !binaryEquality(a, b, e->line);

        if (e->text == "<" || e->text == "<=" ||
            e->text == ">" || e->text == ">=") {

            if (std::holds_alternative<std::string>(a) &&
                std::holds_alternative<std::string>(b)) {
                const auto& x = std::get<std::string>(a);
                const auto& y = std::get<std::string>(b);

                if (e->text == "<") return x < y;
                if (e->text == "<=") return x <= y;
                if (e->text == ">") return x > y;
                return x >= y;
            }

            double x = number(a, e->line, "Comparison");
            double y = number(b, e->line, "Comparison");

            if (e->text == "<") return x < y;
            if (e->text == "<=") return x <= y;
            if (e->text == ">") return x > y;
            return x >= y;
        }

        double x = number(a, e->line, "Arithmetic");
        double y = number(b, e->line, "Arithmetic");

        if (e->text == "-") return x - y;
        if (e->text == "*") return x * y;

        if (e->text == "/") {
            if (y == 0) runtimeError(e->line, "Division by zero");
            return x / y;
        }

        if (e->text == "%") {
            if (y == 0) runtimeError(e->line, "Modulo by zero");
            return std::fmod(x, y);
        }

        if (e->text == "^" || e->text == "**")
            return std::pow(x, y);

        return Null{};
    }

    Value invokeFunctionObject(const Function& f, const std::string& name,
                               const std::vector<Value>& a, int line) {
        if (a.size() != f.params.size()) {
            runtimeError(line, name + " expects " + std::to_string(f.params.size()) + " argument(s)");
        }
        scopes_.emplace_back();
        for (size_t i = 0; i < a.size(); ++i)
            scopes_.back().emplace(f.params[i], Variable{a[i], false, ""});
        Value result = Null{};
        try {
            for (const auto& st : f.body) execute(st);
        } catch (const ReturnSignal& r) {
            result = r.value;
        } catch (...) {
            scopes_.pop_back();
            throw;
        }
        scopes_.pop_back();
        return result;
    }

    Value invokeFunction(const std::string& name, const std::vector<Value>& a, int line) {
        auto it = functions_.find(name);
        if (it == functions_.end()) runtimeError(line, "Unknown function '" + name + "'");
        return invokeFunctionObject(it->second, name, a, line);
    }

    Value call(
        const std::string& name,
        const std::vector<Value>& a,
        int line
    ) {
        auto arity = [&](size_t n) {
            if (a.size() != n) {
                runtimeError(
                    line,
                    name + " expects " + std::to_string(n) +
                    " argument(s)"
                );
            }
        };

        auto unaryMath = [&](auto fn) -> Value {
            arity(1);
            return fn(number(a[0], line, name));
        };

        auto requireString = [&](const Value& value, const std::string& fn) -> const std::string& {
            const auto* v = std::get_if<std::string>(&value);
            if (!v) runtimeError(line, fn + " expects string arguments");
            return *v;
        };

        if (name == "print" || name == "println") {
            for (size_t i = 0; i < a.size(); ++i) {
                if (i) std::cout << " ";
                std::cout << stringify(a[i]);
            }

            std::cout << "\n";
            return Null{};
        }


        // __HYDRO_DRAW_PACKAGE_V010__
        static hydro::draw::Surface __hydro_draw;
        auto __hd_require = [&]() {
            if (!officialPackages_.count("draw"))
                runtimeError(line, "Draw functions require: import pkg official \"draw\"");
        };
        auto __hd_string = [&](std::size_t i, const char* label) -> std::string {
            if (i >= a.size()) runtimeError(line, std::string("missing argument: ") + label);
            if (const auto* value = std::get_if<std::string>(&a[i])) return *value;
            runtimeError(line, std::string(label) + " must be a string");
            return {};
        };
        auto __hd_color = [&](std::size_t i) -> std::string {
            return i < a.size() ? __hd_string(i, "color") : std::string{};
        };

        // __HYDRO_TERMINAL_CANVAS_V050__
        static hydro::terminal::Canvas __hydro_canvas;
        auto __hc_arity = [&](std::size_t minArgs, std::size_t maxArgs, const char* fn) {
            if (a.size() < minArgs || a.size() > maxArgs)
                runtimeError(line, std::string(fn) + " received an invalid number of arguments");
        };
        auto __hc_number = [&](std::size_t i, const char* label) -> double {
            if (i >= a.size()) {
                runtimeError(line, std::string("missing argument: ") + label);
                return 0.0;
            }
            if (const auto* n = std::get_if<double>(&a[i])) return *n;
            if (const auto* b = std::get_if<bool>(&a[i])) return *b ? 1.0 : 0.0;
            runtimeError(line, std::string(label) + " must be a number");
            return 0.0;
        };
        auto __hc_int = [&](std::size_t i, const char* label) -> int {
            const double n = __hc_number(i, label);
            if (!std::isfinite(n) || n < static_cast<double>(std::numeric_limits<int>::min()) ||
                n > static_cast<double>(std::numeric_limits<int>::max())) {
                runtimeError(line, std::string(label) + " is outside the supported integer range");
                return 0;
            }
            return static_cast<int>(n);
        };
        auto __hc_string = [&](std::size_t i, const char* label) -> std::string {
            if (i >= a.size()) {
                runtimeError(line, std::string("missing argument: ") + label);
                return {};
            }
            if (const auto* s = std::get_if<std::string>(&a[i])) return *s;
            runtimeError(line, std::string(label) + " must be a string");
            return {};
        };
        auto __hc_glyph = [&](std::size_t i) -> char {
            const std::string s = __hc_string(i, "glyph");
            return s.empty() ? ' ' : s.front();
        };
        auto __hc_bool = [&](std::size_t i, bool fallback) -> bool {
            if (i >= a.size()) return fallback;
            if (const auto* b = std::get_if<bool>(&a[i])) return *b;
            if (const auto* n = std::get_if<double>(&a[i])) return *n != 0.0;
            runtimeError(line, "filled must be a boolean");
            return fallback;
        };
        
        if (name == "canvas") {
            __hc_arity(2, 3, "canvas");
            const int w = __hc_int(0, "width");
            const int h = __hc_int(1, "height");
            const int f = a.size() == 3 ? __hc_int(2, "fps") : 60;
            if (officialPackages_.count("draw")) __hydro_draw.configure(w, h, f);
            else __hydro_canvas.create(w, h, f);
            return Null{};
        }
        if (name == "canvas_resize") {
            __hc_arity(2, 2, "canvas_resize");
            const int w = __hc_int(0, "width");
            const int h = __hc_int(1, "height");
            if (officialPackages_.count("draw")) __hydro_draw.configure(w, h, __hydro_draw.fps());
            else __hydro_canvas.resize(w, h);
            return Null{};
        }
        if (name == "canvas_fps") {
            __hc_arity(0, 1, "canvas_fps");
            if (officialPackages_.count("draw")) {
                if (a.empty()) return static_cast<double>(__hydro_draw.fps());
                __hydro_draw.setFps(__hc_int(0, "fps"));
                return static_cast<double>(__hydro_draw.fps());
            }
            if (a.empty()) return static_cast<double>(__hydro_canvas.fps());
            __hydro_canvas.setFps(__hc_int(0, "fps"));
            return static_cast<double>(__hydro_canvas.fps());
        }
        if (name == "canvas_clear") {
            __hc_arity(0, 2, "canvas_clear");
            const int bg = a.size() >= 1 ? __hc_int(0, "background color") : 0;
            const int fg = a.size() >= 2 ? __hc_int(1, "foreground color") : 7;
            if (officialPackages_.count("draw")) {
                __hydro_draw.setBackground(hydro::draw::ansi256Color(bg));
                __hydro_draw.setColor(hydro::draw::ansi256Color(fg));
            } else __hydro_canvas.beginFrame(bg, fg);
            return Null{};
        }
        if (name == "canvas_pixel") {
            __hc_arity(3, 5, "canvas_pixel");
            const int fg = a.size() >= 4 ? __hc_int(3, "foreground color") : 7;
            const int bg = a.size() >= 5 ? __hc_int(4, "background color") : 0;
            if (officialPackages_.count("draw"))
                __hydro_draw.pixel(__hc_int(0, "x"), __hc_int(1, "y"), hydro::draw::ansi256Color(fg));
            else __hydro_canvas.pixel(__hc_int(0, "x"), __hc_int(1, "y"), __hc_glyph(2), fg, bg);
            return Null{};
        }
        if (name == "canvas_text") {
            __hc_arity(3, 5, "canvas_text");
            const int fg = a.size() >= 4 ? __hc_int(3, "foreground color") : 7;
            const int bg = a.size() >= 5 ? __hc_int(4, "background color") : 0;
            if (officialPackages_.count("draw"))
                __hydro_draw.text(__hc_int(0, "x"), __hc_int(1, "y"), __hc_string(2, "text"), hydro::draw::ansi256Color(fg), 24);
            else __hydro_canvas.text(__hc_int(0, "x"), __hc_int(1, "y"), __hc_string(2, "text"), fg, bg);
            return Null{};
        }
        if (name == "canvas_rect") {
            __hc_arity(4, 8, "canvas_rect");
            const char glyph = a.size() >= 5 ? __hc_glyph(4) : '#';
            const int fg = a.size() >= 6 ? __hc_int(5, "foreground color") : 7;
            const int bg = a.size() >= 7 ? __hc_int(6, "background color") : 0;
            const bool filled = __hc_bool(7, true);
            const double x = __hc_int(0, "x"), y = __hc_int(1, "y");
            const double w = __hc_int(2, "width"), h = __hc_int(3, "height");
            if (officialPackages_.count("draw")) {
                const std::string c = hydro::draw::ansi256Color(fg);
                if (filled) __hydro_draw.rect(x, y, w, h, c);
                else {
                    __hydro_draw.line(x, y, x + w, y, c, 1);
                    __hydro_draw.line(x + w, y, x + w, y + h, c, 1);
                    __hydro_draw.line(x + w, y + h, x, y + h, c, 1);
                    __hydro_draw.line(x, y + h, x, y, c, 1);
                }
            } else __hydro_canvas.rect(static_cast<int>(x), static_cast<int>(y), static_cast<int>(w),
                                        static_cast<int>(h), glyph, fg, bg, filled);
            return Null{};
        }
        if (name == "canvas_line") {
            __hc_arity(4, 7, "canvas_line");
            const char glyph = a.size() >= 5 ? __hc_glyph(4) : '#';
            const int fg = a.size() >= 6 ? __hc_int(5, "foreground color") : 7;
            const int bg = a.size() >= 7 ? __hc_int(6, "background color") : 0;
            if (officialPackages_.count("draw"))
                __hydro_draw.line(__hc_int(0, "x1"), __hc_int(1, "y1"), __hc_int(2, "x2"),
                                  __hc_int(3, "y2"), hydro::draw::ansi256Color(fg), 2);
            else __hydro_canvas.line(__hc_int(0, "x1"), __hc_int(1, "y1"), __hc_int(2, "x2"),
                                     __hc_int(3, "y2"), glyph, fg, bg);
            return Null{};
        }
        if (name == "canvas_present") {
            __hc_arity(0, 0, "canvas_present");
            return officialPackages_.count("draw")
                ? Value(static_cast<double>(__hydro_draw.present()))
                : Value(__hydro_canvas.present());
        }
        if (name == "canvas_width") {
            __hc_arity(0, 0, "canvas_width");
            return static_cast<double>(officialPackages_.count("draw") ? __hydro_draw.width() : __hydro_canvas.width());
        }
        if (name == "canvas_height") {
            __hc_arity(0, 0, "canvas_height");
            return static_cast<double>(officialPackages_.count("draw") ? __hydro_draw.height() : __hydro_canvas.height());
        }
        if (name == "canvas_frames") {
            __hc_arity(0, 0, "canvas_frames");
            return static_cast<double>(officialPackages_.count("draw") ? __hydro_draw.frames() : __hydro_canvas.frameCount());
        }
        if (name == "canvas_measured_fps") {
            __hc_arity(0, 0, "canvas_measured_fps");
            return officialPackages_.count("draw") ? static_cast<double>(__hydro_draw.fps()) : __hydro_canvas.measuredFps();
        }
        if (name == "canvas_stop") {
            __hc_arity(0, 0, "canvas_stop");
            if (officialPackages_.count("draw")) __hydro_draw.stop();
            else __hydro_canvas.shutdown();
            return Null{};
        }
        if (name == "sleep") {

            if (a.size() != 1 || !std::holds_alternative<double>(a[0]))

                runtimeError(line, "sleep expects one number");

            double sec = std::get<double>(a[0]);

            if (!std::isfinite(sec) || sec < 0 || sec > 60)

                runtimeError(line, "sleep must be between 0 and 60 seconds");

            std::this_thread::sleep_for(std::chrono::duration<double>(sec));

            return Null{};

        }

        if (name == "window") {
            __hd_require();
            __hc_arity(1, 3, "window");
            __hydro_draw.setTitle(__hd_string(0, "window title"));
            if (a.size() == 3)
                __hydro_draw.configure(__hc_int(1, "width"), __hc_int(2, "height"), 60);
            return Null{};
        }
        if (name == "background") {
            __hd_require(); __hc_arity(1, 1, "background");
            __hydro_draw.setBackground(__hd_string(0, "background color"));
            return Null{};
        }
        if (name == "rect" || name == "rectangle" || name == "block") {
            __hd_require(); __hc_arity(4, 5, name.c_str());
            __hydro_draw.rect(__hc_number(0, "x"), __hc_number(1, "y"),
                              __hc_number(2, "width"), __hc_number(3, "height"),
                              a.size() == 5 ? __hd_color(4) : std::string{});
            return Null{};
        }
        if (name == "circle") {
            __hd_require(); __hc_arity(3, 4, "circle");
            __hydro_draw.circle(__hc_number(0, "x"), __hc_number(1, "y"),
                                __hc_number(2, "radius"), a.size() == 4 ? __hd_color(3) : std::string{});
            return Null{};
        }
        if (name == "line") {
            __hd_require(); __hc_arity(4, 6, "line");
            __hydro_draw.line(__hc_number(0, "x1"), __hc_number(1, "y1"),
                              __hc_number(2, "x2"), __hc_number(3, "y2"),
                              a.size() >= 5 ? __hd_color(4) : std::string{},
                              a.size() >= 6 ? __hc_number(5, "thickness") : 2.0);
            return Null{};
        }
        if (name == "pixel") {
            __hd_require(); __hc_arity(2, 3, "pixel");
            __hydro_draw.pixel(__hc_number(0, "x"), __hc_number(1, "y"),
                               a.size() == 3 ? __hd_color(2) : std::string{});
            return Null{};
        }
        if (name == "text") {
            __hd_require(); __hc_arity(3, 5, "text");
            __hydro_draw.text(__hc_number(0, "x"), __hc_number(1, "y"), __hd_string(2, "text"),
                              a.size() >= 4 ? __hd_color(3) : std::string{},
                              a.size() >= 5 ? __hc_int(4, "font size") : 24);
            return Null{};
        }
        if (name == "present") {
            __hd_require(); __hc_arity(0, 0, "present");
            return static_cast<double>(__hydro_draw.present());
        }
        if (name == "fps") {
            __hd_require(); __hc_arity(0, 1, "fps");
            if (a.empty()) return static_cast<double>(__hydro_draw.fps());
            __hydro_draw.setFps(__hc_int(0, "fps"));
            return static_cast<double>(__hydro_draw.fps());
        }
        if (name == "draw_frames") {
            __hd_require(); __hc_arity(0, 0, "draw_frames");
            return static_cast<double>(__hydro_draw.frames());
        }
        if (name == "draw_width") {
            __hd_require(); __hc_arity(0, 0, "draw_width");
            return static_cast<double>(__hydro_draw.width());
        }
        if (name == "draw_height") {
            __hd_require(); __hc_arity(0, 0, "draw_height");
            return static_cast<double>(__hydro_draw.height());
        }
        if (name == "draw_stop") {
            __hd_require(); __hc_arity(0, 0, "draw_stop");
            __hydro_draw.stop();
            return Null{};
        }

        if (name == "clear" || name == "cls") {

            if (!a.empty()) runtimeError(line, "clear expects no arguments");

            std::cout << "\033[2J\033[H" << std::flush;

            return Null{};

        }

        if (name == "set_output_colors" || name == "color") {

            if (a.size() != 1) runtimeError(line, "color expects one argument");

            std::string c = stringify(a[0]);
            if (name == "color" && officialPackages_.count("draw")) {
                if (!std::holds_alternative<std::string>(a[0]))
                    runtimeError(line, "color expects a color string after importing draw");
                __hydro_draw.setColor(c);
                return Null{};
            }

            for (char& ch : c)

                if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');

            static const std::unordered_map<std::string,std::string> colors = {

                {"reset","\033[0m"},{"default","\033[0m"},{"ปกติ","\033[0m"},

                {"red","\033[31m"},{"แดง","\033[31m"},

                {"green","\033[32m"},{"เขียว","\033[32m"},

                {"yellow","\033[33m"},{"เหลือง","\033[33m"},

                {"blue","\033[34m"},{"น้ำเงิน","\033[34m"},

                {"magenta","\033[35m"},{"ม่วง","\033[35m"},

                {"cyan","\033[36m"},{"ฟ้า","\033[36m"},

                {"white","\033[37m"},{"ขาว","\033[37m"},

                {"black","\033[30m"},{"ดำ","\033[30m"},

                {"gray","\033[90m"},{"grey","\033[90m"},{"เทา","\033[90m"}

            };

            auto it = colors.find(c);

            if (it == colors.end()) runtimeError(line, "Unknown color: " + c);

            std::cout << it->second << std::flush;

            return Null{};

        }


        if (name == "ask") {
            if (a.size() > 1)
                runtimeError(line, "ask expects zero or one argument");

            if (!a.empty()) {
                std::cout << stringify(a[0]);
                std::cout.flush();
            }

            std::string answer;
            if (!std::getline(std::cin, answer))
                return Null{};

            return answer;
        }

        if (name == "type") {
            arity(1);
            return valueType(a[0]);
        }

        if (name == "is_type") {
            arity(2);
            const std::string requested = requireString(a[1], name);
            if (requested == "number") return std::holds_alternative<double>(a[0]);
            if (requested == "integer" || requested == "int") {
                const auto* n = std::get_if<double>(&a[0]); return n && isInteger(*n);
            }
            if (requested == "string") return std::holds_alternative<std::string>(a[0]);
            if (requested == "boolean" || requested == "bool") return std::holds_alternative<bool>(a[0]);
            if (requested == "null") return std::holds_alternative<Null>(a[0]);
            if (requested == "object") return std::holds_alternative<ObjectPtr>(a[0]);
            return valueMatchesType(a[0], requested, line);
        }

        if (name == "str") {
            arity(1);
            return stringify(a[0]);
        }

        if (name == "int") {
            arity(1);
            double n = number(a[0], line, "int");
            if (!std::isfinite(n))
                runtimeError(line, "int cannot convert a non-finite number");
            return std::trunc(n);
        }

        if (name == "float") {
            arity(1);
            return number(a[0], line, "float");
        }

        if (name == "bool") {
            arity(1);
            return truthy(a[0]);
        }

        if (name == "assert") {
            if (a.empty() || a.size() > 2)
                runtimeError(line, "assert expects one or two arguments");

            if (!truthy(a[0])) {
                std::string message = a.size() == 2
                    ? stringify(a[1])
                    : "Assertion failed";
                runtimeError(line, message);
            }

            return Null{};
        }

        const bool isHigherOrderMap = name == "map" && a.size() == 2 &&
            std::holds_alternative<CollectionPtr>(a[0]) &&
            std::holds_alternative<std::string>(a[1]);

        if (name == "list" || name == "tuple" ||
            name == "set" || (name == "map" && !isHigherOrderMap)) {
            auto c = std::make_shared<Collection>();

            if (name == "list") c->kind = Collection::Kind::List;
            else if (name == "tuple") c->kind = Collection::Kind::Tuple;
            else if (name == "set") c->kind = Collection::Kind::Set;
            else c->kind = Collection::Kind::Map;

            if (c->kind == Collection::Kind::Map) {
                if (a.size() % 2 != 0)
                    runtimeError(line, "map expects key/value argument pairs");
                for (size_t i = 0; i < a.size(); i += 2) {
                    std::string key = stringify(a[i]);
                    bool replaced = false;
                    for (auto& entry : c->entries) {
                        if (entry.first == key) {
                            entry.second = a[i + 1];
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced) c->entries.emplace_back(key, a[i + 1]);
                }
            } else {
                for (const auto& value : a) {
                    if (c->kind == Collection::Kind::Set) {
                        bool found = false;
                        for (const auto& old : c->items)
                            if (sameValue(old, value)) found = true;
                        if (!found) c->items.push_back(value);
                    } else {
                        c->items.push_back(value);
                    }
                }
            }
            return c;
        }

        if (name == "append" || name == "add") {
            arity(2);
            auto c = collection(a[0], line, name);
            if (name == "append") {
                if (c->kind != Collection::Kind::List)
                    runtimeError(line, "append requires a list");
                c->items.push_back(a[1]);
            } else {
                if (c->kind != Collection::Kind::Set)
                    runtimeError(line, "add requires a set");
                bool found = false;
                for (const auto& old : c->items)
                    if (sameValue(old, a[1])) found = true;
                if (!found) c->items.push_back(a[1]);
            }
            return a[0];
        }

        if (name == "put") {
            arity(3);
            auto c = collection(a[0], line, name);
            if (c->kind != Collection::Kind::Map)
                runtimeError(line, "put requires a map");
            std::string key = stringify(a[1]);
            for (auto& entry : c->entries) {
                if (entry.first == key) {
                    entry.second = a[2];
                    return a[2];
                }
            }
            c->entries.emplace_back(key, a[2]);
            return a[2];
        }

        if (name == "get") {
            arity(2);
            return collectionGet(a[0], a[1], line);
        }

        if (name == "remove") {
            arity(2);
            auto c = collection(a[0], line, name);

            if (c->kind == Collection::Kind::Map) {
                std::string key = stringify(a[1]);
                for (auto it = c->entries.begin(); it != c->entries.end(); ++it) {
                    if (it->first == key) {
                        c->entries.erase(it);
                        return true;
                    }
                }
                return false;
            }

            if (c->kind == Collection::Kind::Tuple)
                runtimeError(line, "Cannot remove from a tuple");

            if (c->kind == Collection::Kind::List) {
                size_t i = checkedIndex(a[1], c->items.size(), line);
                c->items.erase(c->items.begin() + static_cast<long>(i));
                return true;
            }

            for (auto it = c->items.begin(); it != c->items.end(); ++it) {
                if (sameValue(*it, a[1])) {
                    c->items.erase(it);
                    return true;
                }
            }
            return false;
        }

        if (name == "contains") {
            arity(2);
            if (const auto* text = std::get_if<std::string>(&a[0])) {
                const auto* part = std::get_if<std::string>(&a[1]);
                if (!part) runtimeError(line, "contains expects a string search value");
                return text->find(*part) != std::string::npos;
            }
            auto c = collection(a[0], line, name);
            if (c->kind == Collection::Kind::Map) {
                std::string key = stringify(a[1]);
                for (const auto& entry : c->entries)
                    if (entry.first == key) return true;
                return false;
            }
            for (const auto& item : c->items)
                if (sameValue(item, a[1])) return true;
            return false;
        }

        if (name == "find") {
            arity(2);
            const auto& text = requireString(a[0], name);
            const auto& needle = requireString(a[1], name);
            const size_t position = text.find(needle);
            return position == std::string::npos ? -1.0 : static_cast<double>(position);
        }

        if (name == "has_key") {
            arity(2);
            auto c = collection(a[0], line, name);
            if (c->kind != Collection::Kind::Map) runtimeError(line, "has_key requires a map");
            const std::string key = stringify(a[1]);
            for (const auto& entry : c->entries) if (entry.first == key) return true;
            return false;
        }

        if (name == "remove_key") {
            arity(2);
            auto c = collection(a[0], line, name);
            if (c->kind != Collection::Kind::Map) runtimeError(line, "remove_key requires a map");
            const std::string key = stringify(a[1]);
            for (auto it = c->entries.begin(); it != c->entries.end(); ++it) {
                if (it->first == key) { c->entries.erase(it); return true; }
            }
            return false;
        }

        if (name == "keys" || name == "values") {
            arity(1);
            auto c = collection(a[0], line, name);
            if (c->kind != Collection::Kind::Map)
                runtimeError(line, name + " requires a map");
            auto out = std::make_shared<Collection>();
            out->kind = Collection::Kind::List;
            for (const auto& entry : c->entries) {
                if (name == "keys") out->items.push_back(entry.first);
                else out->items.push_back(entry.second);
            }
            return out;
        }

        if (name == "map" || name == "filter") {
            arity(2);
            auto source = collection(a[0], line, name);
            if (source->kind == Collection::Kind::Map) runtimeError(line, name + " currently expects a list, tuple, or set");
            const std::string callback = requireString(a[1], name);
            if (!functions_.count(callback)) runtimeError(line, "Unknown callback function '" + callback + "'");
            auto out = std::make_shared<Collection>();
            out->kind = Collection::Kind::List;
            if (source->items.size() > 100000) runtimeError(line, name + " input exceeds 100,000 items");
            for (const auto& item : source->items) {
                Value mapped = invokeFunction(callback, {item}, line);
                if (name == "map") out->items.push_back(mapped);
                else if (truthy(mapped)) out->items.push_back(item);
            }
            return out;
        }

        if (name == "enumerate") {
            if (a.empty() || a.size() > 2) runtimeError(line, "enumerate expects one or two arguments");
            auto source = collection(a[0], line, name);
            if (source->kind == Collection::Kind::Map) runtimeError(line, "enumerate does not accept a map");
            const double start = a.size() == 2 ? number(a[1], line, name) : 0.0;
            constexpr double safeIndex = 9007199254740991.0;
            if (!isInteger(start) || std::fabs(start) > safeIndex) runtimeError(line, "enumerate start must be a safe integer");
            auto out = std::make_shared<Collection>(); out->kind = Collection::Kind::List;
            if (source->items.size() > 100000) runtimeError(line, "enumerate input exceeds 100,000 items");
            if (!source->items.empty() && start + static_cast<double>(source->items.size() - 1) > safeIndex)
                runtimeError(line, "enumerate result exceeds safe integer range");
            for (size_t i = 0; i < source->items.size(); ++i) {
                auto pair = std::make_shared<Collection>(); pair->kind = Collection::Kind::Tuple;
                pair->items.emplace_back(start + static_cast<double>(i));
                pair->items.push_back(source->items[i]);
                out->items.emplace_back(pair);
            }
            return out;
        }

        if (name == "zip") {
            if (a.size() < 2 || a.size() > 16) runtimeError(line, "zip expects between 2 and 16 collections");
            std::vector<CollectionPtr> sources;
            size_t count = 100000;
            for (const auto& arg : a) {
                auto c = collection(arg, line, name);
                if (c->kind == Collection::Kind::Map) runtimeError(line, "zip does not accept maps");
                sources.push_back(c); count = std::min(count, c->items.size());
            }
            auto out = std::make_shared<Collection>(); out->kind = Collection::Kind::List;
            for (size_t i = 0; i < count; ++i) {
                auto tuple = std::make_shared<Collection>(); tuple->kind = Collection::Kind::Tuple;
                for (const auto& source : sources) tuple->items.push_back(source->items[i]);
                out->items.emplace_back(tuple);
            }
            return out;
        }

        if (name == "pop") {
            if (a.empty() || a.size() > 2)
                runtimeError(line, "pop expects one or two arguments");
            auto c = collection(a[0], line, name);
            if (c->kind != Collection::Kind::List)
                runtimeError(line, "pop requires a list");
            if (c->items.empty())
                runtimeError(line, "Cannot pop from an empty list");
            size_t i = a.size() == 2
                ? checkedIndex(a[1], c->items.size(), line)
                : c->items.size() - 1;
            Value result = c->items[i];
            c->items.erase(c->items.begin() + static_cast<long>(i));
            return result;
        }

        if (name == "now" || name == "timestamp") {
            arity(0);
            return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        }

        if (name == "date" || name == "time" || name == "datetime") {
            arity(0);
            const std::time_t stamp = std::time(nullptr);
            std::tm tm{};
#if defined(_WIN32)
            localtime_s(&tm, &stamp);
#else
            localtime_r(&stamp, &tm);
#endif
            char buffer[64]{};
            const char* format = name == "date" ? "%Y-%m-%d" : (name == "time" ? "%H:%M:%S" : "%Y-%m-%dT%H:%M:%S");
            if (std::strftime(buffer, sizeof(buffer), format, &tm) == 0) runtimeError(line, "Date formatting failed");
            return std::string(buffer);
        }

        if (name == "date_part") {
            arity(2);
            const double seconds = number(a[0], line, name);
            if (!std::isfinite(seconds) || std::fabs(seconds) > 8.64e12) runtimeError(line, "date_part timestamp is out of range");
            const std::string part = requireString(a[1], name);
            const std::time_t stamp = static_cast<std::time_t>(seconds);
            std::tm tm{};
#if defined(_WIN32)
            localtime_s(&tm, &stamp);
#else
            localtime_r(&stamp, &tm);
#endif
            if (part == "year") return static_cast<double>(tm.tm_year + 1900);
            if (part == "month") return static_cast<double>(tm.tm_mon + 1);
            if (part == "day") return static_cast<double>(tm.tm_mday);
            if (part == "hour") return static_cast<double>(tm.tm_hour);
            if (part == "minute") return static_cast<double>(tm.tm_min);
            if (part == "second") return static_cast<double>(tm.tm_sec);
            runtimeError(line, "Unknown date part '" + part + "'");
        }

        if (name == "format_date") {
            arity(2);
            const double seconds = number(a[0], line, name);
            if (!std::isfinite(seconds) || std::fabs(seconds) > 8.64e12) runtimeError(line, "format_date timestamp is out of range");
            const std::string& format = requireString(a[1], name);
            const std::time_t stamp = static_cast<std::time_t>(seconds);
            std::tm tm{};
#if defined(_WIN32)
            localtime_s(&tm, &stamp);
#else
            localtime_r(&stamp, &tm);
#endif
            char buffer[256]{};
            if (std::strftime(buffer, sizeof(buffer), format.c_str(), &tm) == 0) runtimeError(line, "format_date output is empty or too long");
            return std::string(buffer);
        }

        if (name == "duration") {
            arity(2);
            const double amount = number(a[0], line, name);
            const std::string& unit = requireString(a[1], name);
            double factor = 0.0;
            if (unit == "second" || unit == "seconds" || unit == "s") factor = 1.0;
            else if (unit == "minute" || unit == "minutes" || unit == "m") factor = 60.0;
            else if (unit == "hour" || unit == "hours" || unit == "h") factor = 3600.0;
            else if (unit == "day" || unit == "days" || unit == "d") factor = 86400.0;
            else runtimeError(line, "Unknown duration unit '" + unit + "'");
            const double result = amount * factor;
            if (!std::isfinite(result)) runtimeError(line, "Duration result is out of range");
            return result;
        }

        if (name == "sqrt")
            return unaryMath([](double x) {
                if (x < 0) throw std::runtime_error("sqrt domain error");
                return std::sqrt(x);
            });

        if (name == "cbrt")
            return unaryMath([](double x) { return std::cbrt(x); });

        if (name == "sin")
            return unaryMath([](double x) { return std::sin(x); });

        if (name == "cos")
            return unaryMath([](double x) { return std::cos(x); });

        if (name == "tan")
            return unaryMath([](double x) { return std::tan(x); });

        if (name == "asin")
            return unaryMath([](double x) { return std::asin(x); });

        if (name == "acos")
            return unaryMath([](double x) { return std::acos(x); });

        if (name == "atan")
            return unaryMath([](double x) { return std::atan(x); });

        if (name == "log" || name == "log10")
            return unaryMath([](double x) {
                if (x <= 0) throw std::runtime_error("log domain error");
                return std::log10(x);
            });

        if (name == "log2")
            return unaryMath([](double x) {
                if (x <= 0) throw std::runtime_error("log2 domain error");
                return std::log2(x);
            });

        if (name == "ln")
            return unaryMath([](double x) {
                if (x <= 0) throw std::runtime_error("ln domain error");
                return std::log(x);
            });

        if (name == "exp")
            return unaryMath([](double x) { return std::exp(x); });

        if (name == "abs")
            return unaryMath([](double x) { return std::fabs(x); });

        if (name == "floor")
            return unaryMath([](double x) { return std::floor(x); });

        if (name == "ceil")
            return unaryMath([](double x) { return std::ceil(x); });

        if (name == "round")
            return unaryMath([](double x) { return std::round(x); });

        if (name == "deg")
            return unaryMath([](double x) {
                return x * 180.0 / 3.14159265358979323846;
            });

        if (name == "rad")
            return unaryMath([](double x) {
                return x * 3.14159265358979323846 / 180.0;
            });

        if (name == "sign")
            return unaryMath([](double x) {
                return static_cast<double>((x > 0) - (x < 0));
            });

        if (name == "pow") {
            arity(2);
            return std::pow(
                number(a[0], line, name),
                number(a[1], line, name)
            );
        }

        if (name == "root") {
            arity(2);

            double x = number(a[0], line, name);
            double n = number(a[1], line, name);

            if (n == 0)
                runtimeError(line, "root degree cannot be zero");

            if (x < 0 && isInteger(n) &&
                std::fmod(std::fabs(n), 2.0) == 0.0) {
                runtimeError(
                    line,
                    "even root of a negative number is not real"
                );
            }

            return x < 0
                ? -std::pow(-x, 1.0 / n)
                : std::pow(x, 1.0 / n);
        }

        if (name == "logn") {
            arity(2);

            double x = number(a[0], line, name);
            double base = number(a[1], line, name);

            if (x <= 0 || base <= 0 || base == 1) {
                runtimeError(
                    line,
                    "logn requires x > 0 and base > 0, base != 1"
                );
            }

            return std::log(x) / std::log(base);
        }

        if (name == "mod") {
            arity(2);

            double x = number(a[0], line, name);
            double y = number(a[1], line, name);

            if (y == 0) runtimeError(line, "modulo by zero");
            return std::fmod(x, y);
        }

        if (name == "atan2" || name == "hypot") {
            arity(2);

            double x = number(a[0], line, name);
            double y = number(a[1], line, name);

            return name == "atan2"
                ? std::atan2(x, y)
                : std::hypot(x, y);
        }

        if (name == "min" || name == "max" ||
            name == "sum" || name == "mean" ||
            name == "average") {

            if (a.empty())
                runtimeError(line, name + " expects at least one argument");

            double v = number(a[0], line, name);

            for (size_t i = 1; i < a.size(); ++i) {
                double x = number(a[i], line, name);

                if (name == "min") v = std::min(v, x);
                else if (name == "max") v = std::max(v, x);
                else v += x;
            }

            if (name == "mean" || name == "average")
                return v / static_cast<double>(a.size());

            return v;
        }

        if (name == "clamp") {
            arity(3);

            double x = number(a[0], line, name);
            double lo = number(a[1], line, name);
            double hi = number(a[2], line, name);

            if (lo > hi)
                runtimeError(line, "clamp lower bound exceeds upper bound");

            return std::clamp(x, lo, hi);
        }

        if (name == "factorial" || name == "fact") {
            arity(1);

            double x = number(a[0], line, name);

            if (!isInteger(x) || x < 0 || x > 170) {
                runtimeError(
                    line,
                    "factorial requires an integer from 0 to 170"
                );
            }

            double r = 1;

            for (int i = 2; i <= static_cast<int>(x); ++i)
                r *= i;

            return r;
        }

        if (name == "gcd" || name == "lcm" ||
            name == "nCr" || name == "nPr") {

            arity(2);

            double da = number(a[0], line, name);
            double db = number(a[1], line, name);

            constexpr double safeIntegerLimit = 9007199254740991.0;

            if (!isInteger(da) || !isInteger(db) ||
                std::fabs(da) > safeIntegerLimit ||
                std::fabs(db) > safeIntegerLimit) {
                runtimeError(line, name + " requires safe-range integers");
            }

            if (name == "gcd") {
                return static_cast<double>(
                    std::gcd(
                        static_cast<long long>(da),
                        static_cast<long long>(db)
                    )
                );
            }

            if (name == "lcm") {
                long long x = static_cast<long long>(da);
                long long y = static_cast<long long>(db);

                if (x == 0 || y == 0) return 0.0;

                long long ax = x < 0 ? -x : x;
                long long ay = y < 0 ? -y : y;
                long long g = std::gcd(ax, ay);
                long long reduced = ax / g;

                if (reduced >
                    std::numeric_limits<long long>::max() / ay) {
                    runtimeError(
                        line,
                        "lcm result exceeds 64-bit integer range"
                    );
                }

                return static_cast<double>(reduced * ay);
            }

            if (da < 0 || db < 0 || db > da || da > 170) {
                runtimeError(
                    line,
                    name + " requires 0 <= r <= n <= 170"
                );
            }

            double r = 1;
            int n = static_cast<int>(da);
            int k = static_cast<int>(db);

            if (name == "nCr") k = std::min(k, n - k);

            for (int i = 0; i < k; ++i) {
                r *= name == "nCr"
                    ? static_cast<double>(n - i) / (i + 1)
                    : static_cast<double>(n - i);
            }

            return r;
        }

        if (name == "str") {
            arity(1);
            return stringify(a[0]);
        }

        if (name == "num") {
            arity(1);
            return number(a[0], line, name);
        }

        if (name == "bool") {
            arity(1);
            return truthy(a[0]);
        }

        if (name == "type") {
            arity(1);
            return valueType(a[0]);
        }

        if (name == "len") {
            arity(1);

            if (auto p = std::get_if<std::string>(&a[0]))
                return static_cast<double>(p->size());

            if (auto p = std::get_if<CollectionPtr>(&a[0])) {
                if (!*p) return 0.0;
                return static_cast<double>(
                    (*p)->kind == Collection::Kind::Map
                        ? (*p)->entries.size() : (*p)->items.size()
                );
            }

            runtimeError(line, "len expects a string or collection");
        }


        if (name == "read_file" || name == "write_file" || name == "append_file" || name == "file_exists") {
            if (name == "file_exists") {
                arity(1);
                const std::string& path = requireString(a[0], name);
                std::error_code ec;
                return std::filesystem::exists(std::filesystem::path(path), ec) && !ec;
            }
            if (name == "read_file") {
                arity(1);
                const std::string& path = requireString(a[0], name);
                std::ifstream input(path, std::ios::binary);
                if (!input) runtimeError(line, "Cannot read file: " + path);
                input.seekg(0, std::ios::end);
                const std::streamoff size = input.tellg();
                if (size < 0 || size > 16 * 1024 * 1024)
                    runtimeError(line, "File exceeds 16 MB read limit or cannot be sized");
                input.seekg(0, std::ios::beg);
                std::string contents(static_cast<size_t>(size), '\0');
                if (size > 0) input.read(&contents[0], size);
                if (!input && !input.eof()) runtimeError(line, "Failed while reading file: " + path);
                return contents;
            }
            arity(2);
            const std::string& path = requireString(a[0], name);
            const std::string& contents = requireString(a[1], name);
            if (contents.size() > 16 * 1024 * 1024) runtimeError(line, "File write exceeds 16 MB limit");
            std::ofstream output(path, std::ios::binary | (name == "append_file" ? std::ios::app : std::ios::trunc));
            if (!output) runtimeError(line, "Cannot write file: " + path);
            output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            if (!output) runtimeError(line, "Failed while writing file: " + path);
            return static_cast<double>(contents.size());
        }

        if (name == "upper" || name == "lower") {
            arity(1);
            std::string out = requireString(a[0], name);
            std::transform(out.begin(), out.end(), out.begin(), [&](unsigned char ch) {
                return static_cast<char>(name == "upper" ? std::toupper(ch) : std::tolower(ch));
            });
            return out;
        }

        if (name == "trim") {
            arity(1);
            const std::string& value = requireString(a[0], name);
            size_t first = 0;
            while (first < value.size() &&
                   std::isspace(static_cast<unsigned char>(value[first]))) ++first;
            size_t last = value.size();
            while (last > first &&
                   std::isspace(static_cast<unsigned char>(value[last - 1]))) --last;
            return value.substr(first, last - first);
        }

        if (name == "starts_with" || name == "ends_with") {
            arity(2);
            const std::string& value = requireString(a[0], name);
            const std::string& part = requireString(a[1], name);

            if (name == "starts_with")
                return value.size() >= part.size() &&
                       value.compare(0, part.size(), part) == 0;

            return value.size() >= part.size() &&
                   value.compare(value.size() - part.size(), part.size(), part) == 0;
        }

        if (name == "replace") {
            arity(3);
            std::string value = requireString(a[0], name);
            const std::string& from = requireString(a[1], name);
            const std::string& to = requireString(a[2], name);

            if (from.empty())
                runtimeError(line, "replace search text cannot be empty");

            size_t pos = 0;
            size_t replacements = 0;

            while ((pos = value.find(from, pos)) != std::string::npos) {
                if (++replacements > 100000)
                    runtimeError(line, "replace limit exceeded");

                value.replace(pos, from.size(), to);
                pos += to.size();

                if (value.size() > 8 * 1024 * 1024)
                    runtimeError(line, "replace output exceeds 8 MB limit");
            }
            return value;
        }

        if (name == "split") {
            arity(2);
            const std::string& value = requireString(a[0], name);
            const std::string& separator = requireString(a[1], name);

            if (separator.empty())
                runtimeError(line, "split separator cannot be empty");

            auto out = std::make_shared<Collection>();
            out->kind = Collection::Kind::List;

            size_t start = 0;
            size_t pos = 0;

            while ((pos = value.find(separator, start)) != std::string::npos) {
                if (out->items.size() >= 100000)
                    runtimeError(line, "split result exceeds 100,000 items");

                out->items.emplace_back(value.substr(start, pos - start));
                start = pos + separator.size();
            }

            out->items.emplace_back(value.substr(start));
            return out;
        }

        if (name == "join") {
            arity(2);
            auto c = collection(a[0], line, name);

            if (c->kind == Collection::Kind::Map)
                runtimeError(line, "join expects a list, tuple, or set");

            const std::string& separator = requireString(a[1], name);
            std::string out;

            for (size_t i = 0; i < c->items.size(); ++i) {
                if (i) out += separator;
                out += stringify(c->items[i]);

                if (out.size() > 8 * 1024 * 1024)
                    runtimeError(line, "join output exceeds 8 MB limit");
            }
            return out;
        }

        if (name == "repeat") {
            arity(2);
            const std::string& value = requireString(a[0], name);
            double dn = number(a[1], line, name);

            if (!isInteger(dn) || dn < 0 || dn > 1000000)
                runtimeError(line, "repeat count must be an integer from 0 to 1,000,000");

            size_t n = static_cast<size_t>(dn);

            if (!value.empty() && n > (8 * 1024 * 1024) / value.size())
                runtimeError(line, "repeat output exceeds 8 MB limit");

            std::string out;
            out.reserve(value.size() * n);

            for (size_t i = 0; i < n; ++i) out += value;
            return out;
        }

        if (name == "range") {
            if (a.empty() || a.size() > 3)
                runtimeError(line, "range expects one, two, or three arguments");

            double startValue = 0;
            double stopValue = 0;
            double stepValue = 1;

            if (a.size() == 1) {
                stopValue = number(a[0], line, name);
            } else {
                startValue = number(a[0], line, name);
                stopValue = number(a[1], line, name);
                if (a.size() == 3)
                    stepValue = number(a[2], line, name);
            }

            constexpr double safeLimit = 9007199254740991.0;

            if (!isInteger(startValue) || !isInteger(stopValue) ||
                !isInteger(stepValue) ||
                std::fabs(startValue) > safeLimit ||
                std::fabs(stopValue) > safeLimit ||
                std::fabs(stepValue) > safeLimit ||
                stepValue == 0) {
                runtimeError(line, "range requires safe integers and a non-zero step");
            }

            const long long start = static_cast<long long>(startValue);
            const long long stop = static_cast<long long>(stopValue);
            const long long step = static_cast<long long>(stepValue);

            auto out = std::make_shared<Collection>();
            out->kind = Collection::Kind::List;

            long long current = start;

            while (step > 0 ? current < stop : current > stop) {
                if (out->items.size() >= 100000)
                    runtimeError(line, "range exceeds 100,000 items");

                out->items.emplace_back(static_cast<double>(current));
                current += step;
            }

            return out;
        }

        if (name == "first" || name == "last") {
            arity(1);
            auto c = collection(a[0], line, name);

            if (c->kind == Collection::Kind::Map)
                runtimeError(line, name + " expects a list, tuple, or set");

            if (c->items.empty())
                runtimeError(line, name + " cannot read an empty collection");

            return name == "first" ? c->items.front() : c->items.back();
        }

        if (name == "reverse" || name == "sort" ||
            name == "unique" || name == "flatten") {
            arity(1);
            auto source = collection(a[0], line, name);

            if (source->kind != Collection::Kind::List)
                runtimeError(line, name + " currently expects a list");

            auto out = std::make_shared<Collection>();
            out->kind = Collection::Kind::List;
            out->items = source->items;

            if (name == "reverse") {
                std::reverse(out->items.begin(), out->items.end());
                return out;
            }

            if (name == "unique") {
                std::vector<Value> filtered;

                for (const auto& item : out->items) {
                    bool found = false;

                    for (const auto& old : filtered) {
                        if (sameValue(old, item)) {
                            found = true;
                            break;
                        }
                    }

                    if (!found) filtered.push_back(item);
                }

                out->items = std::move(filtered);
                return out;
            }

            if (name == "flatten") {
                std::vector<Value> flattened;

                for (const auto& item : out->items) {
                    if (const auto* nested = std::get_if<CollectionPtr>(&item);
                        nested && *nested &&
                        (*nested)->kind == Collection::Kind::List) {

                        if (flattened.size() + (*nested)->items.size() > 100000)
                            runtimeError(line, "flatten result exceeds 100,000 items");

                        flattened.insert(
                            flattened.end(),
                            (*nested)->items.begin(),
                            (*nested)->items.end()
                        );
                    } else {
                        if (flattened.size() >= 100000)
                            runtimeError(line, "flatten result exceeds 100,000 items");

                        flattened.push_back(item);
                    }
                }

                out->items = std::move(flattened);
                return out;
            }

            if (out->items.size() < 2) return out;

            const bool numbers = std::holds_alternative<double>(out->items[0]);
            const bool strings = std::holds_alternative<std::string>(out->items[0]);

            if (!numbers && !strings)
                runtimeError(line, "sort supports lists of numbers or strings");

            for (const auto& item : out->items) {
                if ((numbers && !std::holds_alternative<double>(item)) ||
                    (strings && !std::holds_alternative<std::string>(item))) {
                    runtimeError(line, "sort requires all list items to have the same type");
                }
            }

            if (numbers) {
                std::stable_sort(
                    out->items.begin(), out->items.end(),
                    [](const Value& x, const Value& y) {
                        return std::get<double>(x) < std::get<double>(y);
                    }
                );
            } else {
                std::stable_sort(
                    out->items.begin(), out->items.end(),
                    [](const Value& x, const Value& y) {
                        return std::get<std::string>(x) < std::get<std::string>(y);
                    }
                );
            }

            return out;
        }

        if (name == "count") {
            arity(2);

            if (const auto* text = std::get_if<std::string>(&a[0])) {
                const std::string& needle = requireString(a[1], name);

                if (needle.empty())
                    return static_cast<double>(text->size() + 1);

                size_t total = 0;
                size_t pos = 0;

                while ((pos = text->find(needle, pos)) != std::string::npos) {
                    ++total;
                    pos += needle.size();
                }

                return static_cast<double>(total);
            }

            auto c = collection(a[0], line, name);

            if (c->kind == Collection::Kind::Map)
                runtimeError(line, "count expects a list, tuple, set, or string");

            size_t total = 0;

            for (const auto& item : c->items)
                if (sameValue(item, a[1])) ++total;

            return static_cast<double>(total);
        }

        if (name == "merge") {
            arity(2);
            auto left = collection(a[0], line, name);
            auto right = collection(a[1], line, name);

            if (left->kind != Collection::Kind::Map ||
                right->kind != Collection::Kind::Map) {
                runtimeError(line, "merge expects two maps");
            }

            auto out = std::make_shared<Collection>();
            out->kind = Collection::Kind::Map;
            out->entries = left->entries;

            for (const auto& entry : right->entries) {
                bool updated = false;

                for (auto& existing : out->entries) {
                    if (existing.first == entry.first) {
                        existing.second = entry.second;
                        updated = true;
                        break;
                    }
                }

                if (!updated) out->entries.push_back(entry);

                if (out->entries.size() > 100000)
                    runtimeError(line, "merge result exceeds 100,000 entries");
            }

            return out;
        }

        return invokeFunction(name, a, line);
    }

    void execute(const StmtPtr& s) {
        switch (s->kind) {
            case Stmt::Kind::Expression:
                (void)evaluate(s->expr);
                break;

            case Stmt::Kind::Variable:
                declare(
                    s->name,
                    s->expr ? evaluate(s->expr) : Value(Null{}),
                    s->constant,
                    s->line,
                    s->typeName
                );
                break;

            case Stmt::Kind::Delete: {
                for (auto it = scopes_.rbegin();
                     it != scopes_.rend(); ++it) {
                    auto f = it->find(s->name);

                    if (f != it->end()) {
                        it->erase(f);
                        return;
                    }
                }

                runtimeError(
                    s->line,
                    "Cannot delete undefined variable '" + s->name + "'"
                );
            }

            case Stmt::Kind::Function:
                functions_[s->name] = Function{s->params, s->body};
                break;

            case Stmt::Kind::TypeAlias:
                if (s->name == s->typeName) runtimeError(s->line, "A type cannot alias itself");
                if (typeAliases_.count(s->name) || classes_.count(s->name)) runtimeError(s->line, "Type or class '" + s->name + "' already exists");
                typeAliases_[s->name] = s->typeName;
                (void)resolveType(s->name, s->line);
                break;

            case Stmt::Kind::Class:
                if (classes_.count(s->name) || typeAliases_.count(s->name)) runtimeError(s->line, "Class or type '" + s->name + "' already exists");
                classes_[s->name] = ClassDef{s->body};
                break;

            case Stmt::Kind::Import:
                try { executePath(s->name); }
                catch (const std::exception& e) { runtimeError(s->line, std::string("Import failed: ") + e.what()); }
                break;

            case Stmt::Kind::PackageImport: {
                const auto open = s->name.find('(');
                const std::string packageName = s->name.substr(0, open);
                if (packageName != "draw")
                    runtimeError(s->line, "Official package '" + packageName + "' is not installed");
                officialPackages_.insert(packageName);
                break;
            }

            case Stmt::Kind::Try:
                try {
                    executeBlock(s->body);
                } catch (const BreakSignal&) {
                    throw;
                } catch (const ContinueSignal&) {
                    throw;
                } catch (const UserThrowSignal& thrown) {
                    scopes_.emplace_back();
                    try { declare(s->catchName.empty() ? "error" : s->catchName, thrown.value, false, s->line); executeBlock(s->elseBody); }
                    catch (...) { scopes_.pop_back(); throw; }
                    scopes_.pop_back();
                } catch (const std::exception& error) {
                    scopes_.emplace_back();
                    try { declare(s->catchName.empty() ? "error" : s->catchName, std::string(error.what()), false, s->line); executeBlock(s->elseBody); }
                    catch (...) { scopes_.pop_back(); throw; }
                    scopes_.pop_back();
                }
                break;

            case Stmt::Kind::Throw:
                throw UserThrowSignal(s->expr ? evaluate(s->expr) : Value(std::string("Thrown error")));

            case Stmt::Kind::Return:
                throw ReturnSignal{
                    s->expr ? evaluate(s->expr) : Value(Null{})
                };

            case Stmt::Kind::Break:
                throw BreakSignal(s->line);

            case Stmt::Kind::Continue:
                throw ContinueSignal(s->line);

            case Stmt::Kind::Block:
                executeBlock(s->body);
                break;

            case Stmt::Kind::If:
                if (truthy(evaluate(s->expr))) {
                    executeBlock(s->body);
                } else if (!s->elseBody.empty()) {
                    executeBlock(s->elseBody);
                }
                break;

            case Stmt::Kind::While: {
                size_t iterations = 0;

                while (truthy(evaluate(s->expr))) {
                    if (++iterations > 1000000) {
                        runtimeError(
                            s->line,
                            "Loop safety limit exceeded (1,000,000 iterations)"
                        );
                    }

                    try {
                        executeBlock(s->body);
                    } catch (const ContinueSignal&) {
                        continue;
                    } catch (const BreakSignal&) {
                        break;
                    }
                }

                break;
            }

            case Stmt::Kind::For: {
                Value source = evaluate(s->expr);
                auto c = collection(source, s->line, "for loop");

                std::vector<Value> snapshot;
                snapshot.reserve(c->kind == Collection::Kind::Map ? c->entries.size() : c->items.size());
                if (c->kind == Collection::Kind::Map) {
                    for (const auto& entry : c->entries)
                        snapshot.push_back(entry.first);
                } else {
                    snapshot = c->items;
                }

                if (snapshot.size() > 1000000)
                    runtimeError(s->line, "Loop safety limit exceeded");

                for (const auto& item : snapshot) {
                    scopes_.emplace_back();

                    try {
                        declare(s->name, item, false, s->line);
                        for (const auto& st : s->body) execute(st);
                    } catch (const ContinueSignal&) {
                        scopes_.pop_back();
                        continue;
                    } catch (const BreakSignal&) {
                        scopes_.pop_back();
                        break;
                    } catch (...) {
                        scopes_.pop_back();
                        throw;
                    }

                    scopes_.pop_back();
                }
                break;
            }
        }
    }

    void executeBlock(const std::vector<StmtPtr>& body) {
        scopes_.emplace_back();

        try {
            for (const auto& s : body) execute(s);
        } catch (...) {
            scopes_.pop_back();
            throw;
        }

        scopes_.pop_back();
    }
};

static bool incomplete(const std::string& s) {
    int braces = 0;
    int parens = 0;

    bool string = false;
    bool escape = false;
    bool lineComment = false;
    char quote = '\0';

    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];

        if (lineComment) {
            if (c == '\n') lineComment = false;
            continue;
        }

        if (string) {
            if (escape) {
                escape = false;
                continue;
            }

            if (c == '\\') {
                escape = true;
                continue;
            }

            if (c == quote) string = false;
            continue;
        }

        if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            lineComment = true;
            ++i;
            continue;
        }

        if (c == '#') {
            lineComment = true;
            continue;
        }

        if (c == '"' || c == '\'') {
            string = true;
            quote = c;
            continue;
        }

        if (c == '{') ++braces;
        else if (c == '}') --braces;
        else if (c == '(') ++parens;
        else if (c == ')') --parens;
    }

    return braces > 0 || parens > 0 || string;
}

static void executeSource(
    Interpreter& interpreter,
    const std::string& source
) {
    Lexer lexer(source);
    Parser parser(lexer.scan());
    interpreter.run(parser.parse());
}

static void executeFile(
    Interpreter& interpreter,
    const std::string& path
) {
    interpreter.executePath(path);
}

static void help() {
    std::cout
        << "Hydro Runtime v0.7.1\n"
        << "  let x = 10       declare variable\n"
        << "  const rate = 2   declare constant\n"
        << "  x = 20           change variable\n"
        << "  delete x         delete variable\n"
        << "  print(x)         print a value\n"
        << "  fn add(a,b) { return a+b }\n"
        << "  if (x > 1) { print(x) }\n"
        << "  while (x > 0) { x = x - 1 }\n"
        << "Math: pi, e, sqrt, cbrt, root, sin, cos, tan, "
        << "asin, acos, atan, atan2, log, log2, logn, ln, exp, "
        << "abs, floor, ceil, round, pow, min, max, sum, mean, "
        << "clamp, factorial, gcd, lcm, nCr, nPr, deg, rad, "
        << "hypot, sign\n"
        << "Strings: upper, lower, trim, starts_with, ends_with, replace, split, join, repeat\n"
        << "Collections: range, first, last, reverse, sort, unique, count, flatten, merge\n"
        << "Dictionary: keys, values, has_key, remove_key\n"
        << "Files: read_file, write_file, append_file, file_exists\n"
        << "Strings: find, contains, replace, split, join\n"
        << "Collections: map(list, \"callback\"), filter, zip, enumerate\n"
        << "Errors: try { ... } catch (err) { ... }, throw value\n"
        << "Modules: import \"path.hydro\", export fn ...\n"
        << "Official Draw: import pkg official \"draw\"; window, canvas, background, color, rect, block, circle, line, pixel, text, present, fps\n"
        << "Types: type Name = number; let x: Name = 1; is_type(x, \"number\")\n"
        << "Objects: class Name { let field = value; fn method(self) { ... } }; new Name()\n"
        << "Date/time: now, timestamp, date, time, datetime, date_part, format_date, duration\n"
        << "REPL: .help .vars .load <file> .clear .reset .version .exit\n";
}

static int repl() {
    Interpreter interpreter;

    std::cout
        << "Hydro Runtime v0.7.1 | type .help for commands\n";

    std::string line;
    std::string buffer;

    while (true) {
        std::cout
            << (buffer.empty() ? "hydro> " : "....> ")
            << std::flush;

        if (!std::getline(std::cin, line)) break;

        if (buffer.empty()) {
            if (line == ".exit" || line == ".quit") break;

            if (line == ".help") {
                help();
                continue;
            }

            if (line == ".vars") {
                interpreter.listVariables();
                continue;
            }

            if (line == ".clear") {
                std::cout << "\033[2J\033[H";
                continue;
            }

            if (line == ".reset") {
                interpreter.reset();
                std::cout << "Environment reset.\n";
                continue;
            }

            if (line == ".version") {
                std::cout << "Hydro Runtime v0.7.1\n";
                continue;
            }

            if (line.rfind(".load ", 0) == 0) {
                try {
                    executeFile(interpreter, line.substr(6));
                    std::cout << "Loaded: " << line.substr(6) << "\n";
                } catch (const std::exception& e) {
                    std::cerr << e.what() << "\n";
                }
                continue;
            }

            if (line.empty()) continue;
        }

        buffer += line;
        buffer += '\n';

        if (incomplete(buffer)) continue;

        try {
            executeSource(interpreter, buffer);
        } catch (const std::exception& e) {
            std::cerr << e.what() << "\n";
        } catch (const ReturnSignal&) {
            std::cerr << "return used outside a function\n";
        }

        buffer.clear();
    }

    return 0;
}

} // namespace hydro

int main(int argc, char** argv) {
    try {
        if (argc == 1) return hydro::repl();

        std::string arg = argv[1];

        if (arg == "--version" || arg == "-v") {
            std::cout << "Hydro Runtime v0.7.1\n";
            return 0;
        }

        if (arg == "--help" || arg == "-h") {
            hydro::help();
            return 0;
        }

        hydro::Interpreter interpreter;

        if (arg == "-e" || arg == "--eval") {
            if (argc < 3) {
                std::cerr << "Usage: hydro -e \"code\"\n";
                return 2;
            }

            std::string source;

            for (int i = 2; i < argc; ++i) {
                if (i > 2) source += ' ';
                source += argv[i];
            }

            hydro::executeSource(interpreter, source);
            return 0;
        }

        hydro::executeFile(interpreter, arg);
        return 0;

    } catch (const std::exception& e) {
        std::cerr << "Hydro Error: " << e.what() << "\n";
        return 1;
    } catch (const hydro::ReturnSignal&) {
        std::cerr << "Hydro Error: return used outside a function\n";
        return 1;
    }
}
