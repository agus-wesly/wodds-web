#pragma once
#include <dds/DdsDcpsInfrastructureC.h>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string_view>

namespace Qos {

struct Labels
{
    const char *reliability;
    const char *durability;
    const char *liveliness;
};


// ---------------------------------------------------------------------------
// Parse (topics.yaml)
// An unknown value is treated as a configuration error: the application exits.
// ---------------------------------------------------------------------------
inline DDS::ReliabilityQosPolicyKind parse_reliability(std::string_view value)
{
    if (value == "reliable")    return DDS::RELIABLE_RELIABILITY_QOS;
    if (value == "best_effort") return DDS::BEST_EFFORT_RELIABILITY_QOS;
    std::cerr << "Unhandled reliability qos" << std::endl;
    exit(69);
}

inline DDS::LivelinessQosPolicyKind parse_liveliness(std::string_view value)
{
    if (value == "manual_by_topic") return DDS::MANUAL_BY_TOPIC_LIVELINESS_QOS;
    if (value == "automatic")       return DDS::AUTOMATIC_LIVELINESS_QOS;
    std::cerr << "Unhandled liveliness qos" << std::endl;
    exit(69);
}

inline DDS::DurabilityQosPolicyKind parse_durability(std::string_view value)
{
    if (value == "volatile")   return DDS::VOLATILE_DURABILITY_QOS;
    if (value == "persistent") return DDS::PERSISTENT_DURABILITY_QOS;
    if (value == "transient")  return DDS::TRANSIENT_DURABILITY_QOS;
    if (value == "transient_local") return DDS::TRANSIENT_LOCAL_DURABILITY_QOS;
    std::cerr << "Unhandled durability qos" << std::endl;
    exit(69);
}

// ---------------------------------------------------------------------------
// Label (UI)
// ---------------------------------------------------------------------------
inline const char *reliability_label(DDS::ReliabilityQosPolicyKind kind)
{
    return kind == DDS::RELIABLE_RELIABILITY_QOS ? "Reliable" : "Best effort";
}

inline const char *durability_label(DDS::DurabilityQosPolicyKind kind)
{
    switch (kind) {
        case DDS::TRANSIENT_LOCAL_DURABILITY_QOS: return "Transient local";
        case DDS::TRANSIENT_DURABILITY_QOS:       return "Transient";
        case DDS::PERSISTENT_DURABILITY_QOS:      return "Persistent";
        default:                                  return "Volatile";
    }
}

inline const char *liveliness_label(DDS::LivelinessQosPolicyKind kind)
{
    switch (kind) {
        case DDS::MANUAL_BY_PARTICIPANT_LIVELINESS_QOS: return "Manual (participant)";
        case DDS::MANUAL_BY_TOPIC_LIVELINESS_QOS:       return "Manual (topic)";
        default:                                        return "Automatic";
    }
}

// ---------------------------------------------------------------------------
// Duration
// ---------------------------------------------------------------------------
inline bool is_infinite(const DDS::Duration_t &d)
{
    return d.sec == DDS::DURATION_INFINITE_SEC;
}

inline void format_duration(const DDS::Duration_t &d, char *buffer, size_t size)
{
    if (is_infinite(d)) {
        snprintf(buffer, size, "infinite");
        return;
    }
    const unsigned long long ms = (unsigned long long)d.sec * 1000 + d.nanosec / 1000000;
    if (ms >= 1000 && ms % 1000 == 0) snprintf(buffer, size, "%llu s", ms / 1000);
    else                              snprintf(buffer, size, "%llu ms", ms);
}

inline Labels make_qos_labels(const DDS::TopicQos &qos)
{
    Labels labels{};
    labels.reliability = Qos::reliability_label(qos.reliability.kind);
    labels.durability = Qos::durability_label(qos.durability.kind);
    labels.liveliness = Qos::liveliness_label(qos.liveliness.kind);
    return labels;
}

} // namespace Qos
