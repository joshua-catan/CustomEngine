#include "ScriptSource.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <string_view>
#include <stdexcept>

namespace
{
constexpr const char* names[] = {"GameObject","Transform","Image","Text","Animation"};
constexpr const char* members[] = {"object","transform","image","text","animation"};

struct Token
{
    std::string_view word;
    size_t start;
};

bool Identifier(char c)
{
    return c == '_' || std::isalpha(static_cast<unsigned char>(c));
}

// Skip strings, comments and directives so examples and method bodies don't create slots.
std::vector<Token> Tokens(const std::string& source)
{
    std::vector<Token> result;
    const std::string_view s(source);
    for (size_t i = 0; i < s.size(); )
    {
        const size_t start = i;
        const char c = s[i++];
        if (std::isspace(static_cast<unsigned char>(c))) continue;
        if (c == '#' || s.substr(start,2) == "//")
        {
            i = s.find('\n',i);
            continue;
        }
        if (s.substr(start,2) == "/*")
        {
            i = s.find("*/",i+1);
            if (i == s.npos) break;
            i += 2;
            continue;
        }
        if (s.substr(start,2) == "R\"")
        {
            const auto open = s.find('(',i+1);
            if (open == s.npos) break;
            const auto end = ")" + std::string(s.substr(i+1,open-i-1)) + "\"";
            i = s.find(end,open+1);
            if (i == s.npos) break;
            i += end.size();
            continue;
        }
        if (c == '"' || c == '\'')
        {
            while (i < s.size())
            {
                const char ch = s[i++];
                if (ch == c) break;
                if (ch == '\\' && i < s.size()) ++i;
            }
            continue;
        }
        if (Identifier(c))
            while (i < s.size() && (Identifier(s[i]) || std::isdigit(static_cast<unsigned char>(s[i])))) ++i;
        result.push_back({s.substr(start,i-start),start});
    }
    return result;
}
}

const char* ScriptTypeName(ScriptType type) { return names[static_cast<size_t>(type)]; }

bool AcceptsScriptField(ScriptType type, const GameObject& object)
{
    switch (type)
    {
    case ScriptType::Animation: return object.animator.has_value();
    case ScriptType::GameObject: return true;
    case ScriptType::Transform: return object.transform;
    case ScriptType::Image: return object.ui && object.kind == ObjectKind::Image;
    case ScriptType::Text: return object.ui && object.kind == ObjectKind::Text;
    }
    return false;
}

ScriptSource ReadScript(const std::filesystem::path& path)
{
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot read " + path.filename().u8string());
    std::string source((std::istreambuf_iterator<char>(input)),{});
    if (source.compare(0,3,"\xef\xbb\xbf") == 0) source.erase(0,3);
    const auto tokens = Tokens(source);
    const auto word = [&](size_t i) { return i < tokens.size() ? tokens[i].word : std::string_view{}; };
    ScriptSource result;
    size_t cursor = 0;
    int depth = 0;
    bool exposed = false, start = false;
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        if (!depth)
        {
            if ((word(i) != "class" && word(i) != "struct") || word(i+2) != ":") continue;
            size_t base = i+3;
            if (word(base) == "public") ++base;
            if ((word(base)!="Script" && word(base)!="Component") || word(base+1)!="{") continue;
            if (word(base)=="Component")
            {
                // A component with no explicit constructor can use the concise SDK form.
                bool constructor=false;
                for (size_t k=base+2; k<tokens.size() && word(k)!="}"; ++k)
                    if ((word(k)==word(i+1) && word(k+1)=="(") ||
                        (word(k)=="using" && (word(k+1)=="Component" || word(k+1)=="Script")))
                        constructor=true;
                if (!constructor)
                {
                    const auto end=tokens[base+1].start+1;
                    result.code.append(source,cursor,end-cursor);
                    result.code+=" using Script::Script; ";
                    cursor=end;
                }
            }
            exposed = word(i) == "struct";
            depth = 1;
            start = true;
            i = base+1;
            continue;
        }
        if (word(i) == "{") { ++depth; continue; }
        if (word(i) == "}") { --depth; start = true; continue; }
        if (depth != 1) continue;
        if (word(i) == ";") { start = true; continue; }
        if (!start) continue;
        if ((word(i) == "public" || word(i) == "private" || word(i) == "protected") && word(i+1) == ":")
        {
            exposed = word(i) == "public";
            ++i;
            continue;
        }
        start = false;
        const bool shorthand = word(i) == "public";
        if (!exposed && !shorthand) continue;
        size_t j = i + shorthand;
        size_t type = 0;
        const auto fieldType = word(j) == "animation" ? "Animation" : word(j);
        while (type < std::size(names) && fieldType != names[type]) ++type;
        if (type == std::size(names)) continue;
        ++j;
        const bool pointer = word(j) == "*";
        if (pointer) ++j;
        if (word(j).empty() || !Identifier(word(j).front())) continue;
        const auto name = word(j++);
        if (word(j) == "{" && word(j+1) == "}") j += 2;
        if (word(j) == "=" && word(j+1) == "nullptr") j += 2;
        if (word(j) != ";") continue;

        // Bind before Start, leaving the original file and line numbering intact.
        result.code.append(source,cursor,tokens[i].start-cursor);
        if (shorthand) result.code += "public: ";
        result.code += std::string(names[type]) + (pointer ? "* " : " ") + std::string(name) + " = ";
        const auto slot = "Script::BindingAt(" + std::to_string(result.fields.size()) + ")." + members[type];
        result.code += (pointer ? slot : "Script::Value(" + slot + ")") + ";";
        if (shorthand && !exposed) result.code += " private:";
        cursor = tokens[j].start + 1;
        result.code.append(std::count(source.begin()+tokens[i].start,source.begin()+cursor,'\n'),'\n');
        result.fields.push_back({static_cast<ScriptType>(type),std::string(name)});
        i = j;
        start = true;
    }
    result.code.append(source,cursor);
    return result;
}
