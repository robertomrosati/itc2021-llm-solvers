#include "xml.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace xml {

const Node* Node::child(const std::string& n) const {
  for (auto& c : children)
    if (c->name == n) return c.get();
  return nullptr;
}

std::vector<const Node*> Node::all(const std::string& n) const {
  std::vector<const Node*> r;
  for (auto& c : children)
    if (c->name == n) r.push_back(c.get());
  return r;
}

const std::string& Node::attr(const std::string& a) const {
  auto it = attrs.find(a);
  if (it == attrs.end()) throw std::runtime_error("element <" + name + "> has no attribute '" + a + "'");
  return it->second;
}

std::string Node::attr_or(const std::string& a, const std::string& def) const {
  auto it = attrs.find(a);
  return it == attrs.end() ? def : it->second;
}

std::string trim(const std::string& s) {
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return "";
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

static std::string unescape(const std::string& s) {
  if (s.find('&') == std::string::npos) return s;
  std::string r;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '&') {
      r += s[i];
      continue;
    }
    size_t e = s.find(';', i);
    if (e == std::string::npos) {
      r += s[i];
      continue;
    }
    std::string ent = s.substr(i + 1, e - i - 1);
    if (ent == "lt") r += '<';
    else if (ent == "gt") r += '>';
    else if (ent == "amp") r += '&';
    else if (ent == "quot") r += '"';
    else if (ent == "apos") r += '\'';
    else r += s.substr(i, e - i + 1);
    i = e;
  }
  return r;
}

namespace {
struct Parser {
  const std::string& s;
  size_t p = 0;
  explicit Parser(const std::string& str) : s(str) {}

  [[noreturn]] void fail(const std::string& msg) {
    throw std::runtime_error("XML parse error at offset " + std::to_string(p) + ": " + msg);
  }
  static bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
  void skip_space() {
    while (p < s.size() && is_space(s[p])) ++p;
  }
  bool starts(const char* t) const { return s.compare(p, std::char_traits<char>::length(t), t) == 0; }

  // Skips prolog items (<?...?>, <!--...-->, <!DOCTYPE ...>) at the current position.
  bool skip_misc() {
    if (starts("<?")) {
      size_t e = s.find("?>", p);
      if (e == std::string::npos) fail("unterminated processing instruction");
      p = e + 2;
      return true;
    }
    if (starts("<!--")) {
      size_t e = s.find("-->", p);
      if (e == std::string::npos) fail("unterminated comment");
      p = e + 3;
      return true;
    }
    if (starts("<!")) {
      size_t e = s.find('>', p);
      if (e == std::string::npos) fail("unterminated declaration");
      p = e + 1;
      return true;
    }
    return false;
  }

  std::string read_name() {
    size_t b = p;
    while (p < s.size() && !is_space(s[p]) && s[p] != '>' && s[p] != '/' && s[p] != '=') ++p;
    if (b == p) fail("expected a name");
    return s.substr(b, p - b);
  }

  std::unique_ptr<Node> element() {
    if (p >= s.size() || s[p] != '<') fail("expected '<'");
    ++p;
    auto node = std::make_unique<Node>();
    node->name = read_name();
    // attributes
    for (;;) {
      skip_space();
      if (p >= s.size()) fail("unexpected end in tag");
      if (s[p] == '/') {
        if (p + 1 >= s.size() || s[p + 1] != '>') fail("expected '/>'");
        p += 2;
        return node;
      }
      if (s[p] == '>') {
        ++p;
        break;
      }
      std::string an = read_name();
      skip_space();
      if (p >= s.size() || s[p] != '=') fail("expected '=' after attribute " + an);
      ++p;
      skip_space();
      if (p >= s.size() || (s[p] != '"' && s[p] != '\'')) fail("expected quote");
      char q = s[p++];
      size_t e = s.find(q, p);
      if (e == std::string::npos) fail("unterminated attribute value");
      node->attrs[an] = unescape(s.substr(p, e - p));
      p = e + 1;
    }
    // content
    for (;;) {
      if (p >= s.size()) fail("unexpected end inside <" + node->name + ">");
      if (s[p] == '<') {
        if (starts("</")) {
          p += 2;
          std::string en = read_name();
          if (en != node->name) fail("mismatched closing tag </" + en + "> for <" + node->name + ">");
          skip_space();
          if (p >= s.size() || s[p] != '>') fail("expected '>'");
          ++p;
          node->text = trim(node->text);
          return node;
        }
        if (starts("<![CDATA[")) {
          size_t e = s.find("]]>", p);
          if (e == std::string::npos) fail("unterminated CDATA");
          node->text += s.substr(p + 9, e - p - 9);
          p = e + 3;
          continue;
        }
        if (skip_misc()) continue;
        node->children.push_back(element());
      } else {
        size_t e = s.find('<', p);
        if (e == std::string::npos) e = s.size();
        node->text += unescape(s.substr(p, e - p));
        p = e;
      }
    }
  }

  std::unique_ptr<Node> document() {
    // skip BOM
    if (starts("\xEF\xBB\xBF")) p += 3;
    for (;;) {
      skip_space();
      if (!skip_misc()) break;
    }
    auto root = element();
    return root;
  }
};
}  // namespace

std::unique_ptr<Node> parse(const std::string& text) {
  Parser ps(text);
  return ps.document();
}

std::unique_ptr<Node> parse_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open " + path);
  std::stringstream ss;
  ss << in.rdbuf();
  return parse(ss.str());
}

}  // namespace xml
