// Minimal XML reader, sufficient for the RobinX/ITC2021 instance and solution files:
// elements, attributes, text content, comments, processing instructions.
// No namespaces, no DTDs, no CDATA beyond plain copying, entities limited to the five
// predefined ones.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace xml {

struct Node {
  std::string name;
  std::map<std::string, std::string> attrs;
  std::string text;  // concatenated character data directly inside this element
  std::vector<std::unique_ptr<Node>> children;

  const Node* child(const std::string& n) const;           // first child with this name
  std::vector<const Node*> all(const std::string& n) const;  // all children with this name
  bool has(const std::string& a) const { return attrs.count(a) > 0; }
  const std::string& attr(const std::string& a) const;  // throws if missing
  std::string attr_or(const std::string& a, const std::string& def) const;
};

// Parses a whole document and returns its root element. Throws std::runtime_error.
std::unique_ptr<Node> parse(const std::string& text);
std::unique_ptr<Node> parse_file(const std::string& path);

std::string trim(const std::string& s);

}  // namespace xml
