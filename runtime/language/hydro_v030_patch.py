from pathlib import Path
import shutil, datetime, sys

p = Path("src/main.cpp")
s = p.read_text()

def patch(old, new, label):
    global s
    n = s.count(old)
    if n != 1:
        raise RuntimeError(f"{label}: expected 1 match, found {n}")
    s = s.replace(old, new, 1)

backup = Path("backups") / (
    "main.cpp.pre-v030." +
    datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
)
backup.parent.mkdir(parents=True, exist_ok=True)
shutil.copy2(p, backup)

# Recursive collection value model
patch(
'''struct Null {};
using Value = std::variant<Null, double, std::string, bool>;
''',
'''struct Null {};
struct Collection;
using CollectionPtr = std::shared_ptr<Collection>;
using Value = std::variant<Null, double, std::string, bool, CollectionPtr>;

struct Collection {
    enum class Kind { List, Tuple, Map, Set } kind;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> entries;
};
''',
"collection value model"
)

patch(
'''    if (std::holds_alternative<std::string>(v)) return "string";
    return "boolean";
''',
'''    if (std::holds_alternative<std::string>(v)) return "string";
    if (std::holds_alternative<bool>(v)) return "boolean";
    auto p = std::get<CollectionPtr>(v);
    if (!p) return "null";
    switch (p->kind) {
        case Collection::Kind::List: return "list";
        case Collection::Kind::Tuple: return "tuple";
        case Collection::Kind::Map: return "map";
        case Collection::Kind::Set: return "set";
    }
    return "collection";
''',
"valueType"
)

patch(
'''    if (auto p = std::get_if<std::string>(&v)) return *p;
    return std::get<bool>(v) ? "true" : "false";
''',
'''    if (auto p = std::get_if<std::string>(&v)) return *p;
    if (auto p = std::get_if<bool>(&v)) return *p ? "true" : "false";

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
''',
"stringify collections"
)

patch(
'''    return !std::get<std::string>(v).empty();
''',
'''    if (auto p = std::get_if<std::string>(&v)) return !p->empty();
    auto c = std::get<CollectionPtr>(v);
    return c && (!c->items.empty() || !c->entries.empty());
''',
"collection truthiness"
)

patch(
'''                case '(': case ')': case '{': case '}':
                case ',': case ';':
''',
'''                case '(': case ')': case '{': case '}':
                case '[': case ']':
                case ',': case ';':
''',
"bracket tokens"
)

patch(
'''        Literal, Variable, Unary, Binary, Assign, Call
''',
'''        Literal, Variable, Unary, Binary, Assign,
        Call, ListLiteral, Index, IndexAssign
''',
"expression kinds"
)

patch(
'''        Return, If, While, Block
''',
'''        Return, If, While, For, Block
''',
"statement kinds"
)

# Assignment to indexed collection members
patch(
'''            if (e->kind != Expr::Kind::Variable)
                fail(op, "Invalid assignment target");

            auto a = make(Expr::Kind::Assign, op.line, e->text);
            a->right = value;
            return a;
''',
'''            if (e->kind == Expr::Kind::Variable) {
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

            fail(op, "Invalid assignment target");
''',
"indexed assignment parser"
)

# For loop parser
anchor = '''        if (matchText("while")) {
'''
for_parser = '''        if (matchText("for")) {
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

'''
patch(anchor, for_parser + anchor, "for parser")

# Postfix calls and indexing
old_call = '''        while (matchText("(")) {
            Token open = previous();

            if (e->kind != Expr::Kind::Variable)
                fail(open, "Only named functions can be called");

            auto c = make(Expr::Kind::Call, open.line, e->text);
            skipNewlines();

            if (!checkText(")")) {
                do {
                    c->args.push_back(expression());
                    skipNewlines();
                } while (matchText(","));
            }

            consumeText(")", "Expected ')' after arguments");
            e = c;
        }

        return e;
'''
new_call = '''        while (true) {
            if (matchText("(")) {
                Token open = previous();

                if (e->kind != Expr::Kind::Variable)
                    fail(open, "Only named functions can be called");

                auto c = make(Expr::Kind::Call, open.line, e->text);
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
'''
patch(old_call, new_call, "postfix index parser")

# List literal
patch(
'''        if (matchText("(")) {
            ExprPtr e = expression();
            consumeText(")", "Expected ')' after expression");
            return e;
        }

        fail(peek(), "Expected an expression");
''',
'''        if (matchText("[")) {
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
''',
"list literal parser"
)

# Collection helper methods in Interpreter
patch(
'''    Value evaluate(const ExprPtr& e) {
''',
'''    CollectionPtr collection(
        const Value& v, int line, const std::string& operation
    ) {
        auto p = std::get_if<CollectionPtr>(&v);
        if (!p || !*p)
            runtimeError(line, operation + " requires a collection");
        return *p;
    }

    bool sameValue(const Value& a, const Value& b) const {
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

    Value evaluate(const ExprPtr& e) {
''',
"collection helper methods"
)

# Evaluation
patch(
'''            case Expr::Kind::Call: {
                std::vector<Value> args;

                for (const auto& a : e->args)
                    args.push_back(evaluate(a));

                return call(e->text, args, e->line);
            }
''',
'''            case Expr::Kind::Call: {
                std::vector<Value> args;

                for (const auto& a : e->args)
                    args.push_back(evaluate(a));

                return call(e->text, args, e->line);
            }

            case Expr::Kind::ListLiteral: {
                auto c = std::make_shared<Collection>();
                c->kind = Collection::Kind::List;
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
''',
"collection evaluation"
)

# Collection builtins before math builtins
patch(
'''        if (name == "sqrt")
''',
'''        if (name == "list" || name == "tuple" ||
            name == "set" || name == "map") {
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

        if (name == "sqrt")
''',
"collection builtins"
)

# Extend len
patch(
'''            if (auto p = std::get_if<std::string>(&a[0]))
                return static_cast<double>(p->size());

            runtimeError(line, "len currently accepts a string");
''',
'''            if (auto p = std::get_if<std::string>(&a[0]))
                return static_cast<double>(p->size());

            if (auto p = std::get_if<CollectionPtr>(&a[0])) {
                if (!*p) return 0.0;
                return static_cast<double>(
                    (*p)->kind == Collection::Kind::Map
                        ? (*p)->entries.size() : (*p)->items.size()
                );
            }

            runtimeError(line, "len expects a string or collection");
''',
"len collections"
)

# For execution
patch(
'''            case Stmt::Kind::While: {
                size_t iterations = 0;

                while (truthy(evaluate(s->expr))) {
                    if (++iterations > 1000000) {
                        runtimeError(
                            s->line,
                            "Loop safety limit exceeded (1,000,000 iterations)"
                        );
                    }

                    executeBlock(s->body);
                }

                break;
            }
''',
'''            case Stmt::Kind::While: {
                size_t iterations = 0;

                while (truthy(evaluate(s->expr))) {
                    if (++iterations > 1000000) {
                        runtimeError(
                            s->line,
                            "Loop safety limit exceeded (1,000,000 iterations)"
                        );
                    }

                    executeBlock(s->body);
                }

                break;
            }

            case Stmt::Kind::For: {
                Value source = evaluate(s->expr);
                auto c = collection(source, s->line, "for loop");

                std::vector<Value> snapshot;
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
                    } catch (...) {
                        scopes_.pop_back();
                        throw;
                    }
                    scopes_.pop_back();
                }
                break;
            }
''',
"for execution"
)

# Version strings
s = s.replace("Hydro Runtime v0.2.0", "Hydro Runtime v0.3.0")

p.write_text(s)
print("PATCH_APPLIED")
print("Backup:", backup)
