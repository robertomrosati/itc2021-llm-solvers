#include "xml.h"

#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace itc {

const std::string* XmlNode::attr(const std::string& key) const {
    for (const auto& kv : attrs)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

const XmlNode* XmlNode::child(const std::string& name) const {
    for (const auto& c : children)
        if (c->tag == name) return c.get();
    return nullptr;
}

const XmlNode* XmlNode::find(const std::string& name) const {
    for (const auto& c : children) {
        if (c->tag == name) return c.get();
        if (const XmlNode* r = c->find(name)) return r;
    }
    return nullptr;
}

namespace {

std::string decode_entities(const std::string& s) {
    if (s.find('&') == std::string::npos) return s;
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos) {
            out += s[i];
            continue;
        }
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            long code = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')
                            ? std::strtol(ent.c_str() + 2, nullptr, 16)
                            : std::strtol(ent.c_str() + 1, nullptr, 10);
            if (code < 128) out += static_cast<char>(code);
        } else {
            out += s.substr(i, semi - i + 1);
        }
        i = semi;
    }
    return out;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

}  // namespace

std::unique_ptr<XmlNode> parse_xml(const std::string& src) {
    auto root = std::make_unique<XmlNode>();
    root->tag = "#document";
    std::vector<XmlNode*> stack{root.get()};
    size_t i = 0, n = src.size();
    while (i < n) {
        if (src[i] != '<') {
            size_t j = src.find('<', i);
            if (j == std::string::npos) j = n;
            stack.back()->text += decode_entities(src.substr(i, j - i));
            i = j;
            continue;
        }
        if (src.compare(i, 4, "<!--") == 0) {
            size_t j = src.find("-->", i + 4);
            if (j == std::string::npos) throw std::runtime_error("unterminated comment");
            i = j + 3;
            continue;
        }
        if (src.compare(i, 2, "<?") == 0) {
            size_t j = src.find("?>", i + 2);
            if (j == std::string::npos) throw std::runtime_error("unterminated processing instruction");
            i = j + 2;
            continue;
        }
        if (src.compare(i, 2, "<!") == 0) {
            size_t j = src.find('>', i + 2);
            if (j == std::string::npos) throw std::runtime_error("unterminated declaration");
            i = j + 1;
            continue;
        }
        if (src.compare(i, 2, "</") == 0) {
            size_t j = src.find('>', i + 2);
            if (j == std::string::npos) throw std::runtime_error("unterminated closing tag");
            std::string name = trim(src.substr(i + 2, j - i - 2));
            if (stack.size() <= 1 || stack.back()->tag != name)
                throw std::runtime_error("mismatched closing tag </" + name + ">");
            stack.back()->text = trim(stack.back()->text);
            stack.pop_back();
            i = j + 1;
            continue;
        }
        // Opening or self-closing tag.
        size_t j = i + 1;
        while (j < n && !std::isspace(static_cast<unsigned char>(src[j])) && src[j] != '>' && src[j] != '/') ++j;
        auto node = std::make_unique<XmlNode>();
        node->tag = src.substr(i + 1, j - i - 1);
        bool self_closing = false;
        while (j < n) {
            while (j < n && std::isspace(static_cast<unsigned char>(src[j]))) ++j;
            if (j >= n) throw std::runtime_error("unterminated tag <" + node->tag);
            if (src[j] == '/') {
                self_closing = true;
                ++j;
                continue;
            }
            if (src[j] == '>') {
                ++j;
                break;
            }
            size_t k = j;
            while (k < n && src[k] != '=' && !std::isspace(static_cast<unsigned char>(src[k])) && src[k] != '>') ++k;
            std::string key = src.substr(j, k - j);
            while (k < n && std::isspace(static_cast<unsigned char>(src[k]))) ++k;
            if (k >= n || src[k] != '=') throw std::runtime_error("attribute without value in <" + node->tag);
            ++k;
            while (k < n && std::isspace(static_cast<unsigned char>(src[k]))) ++k;
            if (k >= n || (src[k] != '"' && src[k] != '\'')) throw std::runtime_error("unquoted attribute in <" + node->tag);
            char q = src[k];
            size_t e = src.find(q, k + 1);
            if (e == std::string::npos) throw std::runtime_error("unterminated attribute in <" + node->tag);
            node->attrs.emplace_back(key, decode_entities(src.substr(k + 1, e - k - 1)));
            j = e + 1;
        }
        XmlNode* raw = node.get();
        stack.back()->children.push_back(std::move(node));
        if (!self_closing) stack.push_back(raw);
        i = j;
    }
    if (stack.size() != 1) throw std::runtime_error("unterminated element <" + stack.back()->tag + ">");
    return root;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

}  // namespace itc
