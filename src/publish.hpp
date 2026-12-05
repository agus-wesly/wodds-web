#pragma once
// Publish JSON text to a topic.

#include <functional>
#include <string_view>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

// json_data must be a JSON array; each element is published as one sample
inline bool publish_json_array_string(std::string_view json_data, const std::function<bool(const char*)> topic_write_string) {
    rapidjson::Document doc;
    doc.Parse(json_data.data());
    if (!doc.IsArray()) {
        return false;
    }
    const auto doc_size = doc.Size();
    if (doc_size == 0) return false;

    for (const auto& element : doc.GetArray()) {
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        element.Accept(writer);

        if (!topic_write_string(buffer.GetString())) {
            return false;
        }
    }

    return true;
}
