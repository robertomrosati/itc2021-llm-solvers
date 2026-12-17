// Minimal XML reader for RobinX instance and solution files.
// Supports elements, attributes, text, comments, processing instructions and
// the five predefined entities. No namespaces, no DTD processing.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace itc {

struct XmlNode {
    std::string tag;
    std::vector<std::pair<std::string, std::string>> attrs;
    std::string text;
    std::vector<std::unique_ptr<XmlNode>> children;

    const std::string* attr(const std::string& key) const;
    const XmlNode* child(const std::string& name) const;
    // Depth-first search for the first descendant with the given tag.
    const XmlNode* find(const std::string& name) const;
};

std::unique_ptr<XmlNode> parse_xml(const std::string& src);
std::string read_file(const std::string& path);

}  // namespace itc
