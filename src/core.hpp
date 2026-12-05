#pragma once
// DDS core: the list of topics with their writers, plus what is needed to create a reader on demand.
// NOTE: this header defines typeSupportFactory (generated.hpp) and ryml,
// so it must only be included from one .cpp.

#include <dds/DCPS/Service_Participant.h>
#include <dds/DCPS/Marked_Default_Qos.h>
#include <atomic>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#define RYML_SINGLE_HDR_DEFINE_NOW
#include "third_party/rapidyaml/ryml_all.hpp"

#include "generated.hpp"
#include "qos.hpp"

struct Worker
{
    std::thread job;
    std::atomic<bool> running = false;
};

struct Topic {
    const char* name;
    const char* idl_filename;
    DDS::TopicQos qos;

    // Publisher stuff
    std::function<bool(const void*)> write;
    std::function<bool(const char*)> write_string;
    std::function<std::string()> generate_default_json_str;

    // Subscriber stuff
    DDS::Topic_var topic;
    DDS::DataReaderQos reader_qos;
    std::function<std::function<bool(std::string&)>(DDS::DataReader_ptr)> bind_reader;
};

struct Topics {
    std::vector<const char*> name;
    std::vector<const char*> idl_filename;
    std::vector<DDS::TopicQos> qos;
    std::vector<std::function<bool(const void*)>> write;
    std::vector<std::function<bool(const char*)>> write_string;
    std::vector<std::function<std::string()>> generate_default_json_str;
    std::vector<DDS::Topic_var> topic;
    std::vector<DDS::DataReaderQos> reader_qos;
    std::vector<std::function<std::function<bool(std::string&)>(DDS::DataReader_ptr)>> bind_reader;
    DDS::Subscriber_var subscriber; // shared by every on-demand reader
};

inline Topics load_topics(DDS::DomainParticipant_ptr participant, const std::string& yaml_path = "../topics.yaml") {
    auto publisher = participant->create_publisher(PUBLISHER_QOS_DEFAULT, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);
    if (!publisher) {
        throw std::runtime_error("create_publisher failed." );
    }

    auto subscriber = participant->create_subscriber(SUBSCRIBER_QOS_DEFAULT, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);
    if (!subscriber) {
        throw std::runtime_error("create_subscriber failed." );
    }

    // Setup Topics from config
    std::ifstream ifs(yaml_path, std::ios::binary);
    if (!ifs.is_open()) {
        throw std::runtime_error("Could not open file " + yaml_path);
    }

    std::string yaml_content(
        (std::istreambuf_iterator<char>(ifs)),
        std::istreambuf_iterator<char>()
    );

    ryml::Tree tree = ryml::parse_in_place(ryml::to_substr(yaml_content));

    // Setup topics based on topics.yaml file
    // ===============================================
    Topics topics{};
    topics.subscriber = subscriber;
    for (ryml::NodeRef item: tree.rootref()) {
        if (!item.is_map()) throw std::runtime_error("Must be an object");

        Topic topic_entry{};
        participant->get_default_topic_qos(topic_entry.qos);

        if (item.has_child("name")) {
            const auto val = item["name"].val();
            char *ptr = new char[val.len + 1]; std::memcpy(ptr, val.str, val.len); ptr[val.len] = '\0';
            topic_entry.name = ptr;
        }
        if (item.has_child("idlFileName")) {
            const auto val = item["idlFileName"].val();
            char *ptr = new char[val.len + 1]; std::memcpy(ptr, val.str, val.len); ptr[val.len] = '\0';
            topic_entry.idl_filename = ptr;
        }
        if (item.has_child("qos") && item["qos"].is_map()) {
            auto qos_obj = item["qos"];

            if (qos_obj.has_child("reliability") && qos_obj["reliability"].is_map()) {
                const auto val = qos_obj["reliability"]["kind"].val();
                auto v = Qos::parse_reliability(std::string_view(val.str, val.len));
                topic_entry.qos.reliability.kind = v;

                if (qos_obj["reliability"].has_child("max_blocking_time_sec")) {
                    const auto val = qos_obj["reliability"]["max_blocking_time_sec"].val();
                    topic_entry.qos.reliability.max_blocking_time.sec = std::stod(std::string(val.str,val.len));
                }
                if (qos_obj["reliability"].has_child("max_blocking_time_nanosec")) {
                    const auto val = qos_obj["reliability"]["max_blocking_time_nanosec"].val();
                    topic_entry.qos.reliability.max_blocking_time.nanosec = std::stod(std::string(val.str,val.len));
                }
            }
            if (qos_obj.has_child("liveliness") && qos_obj["liveliness"].is_map()) {
                const auto val = qos_obj["liveliness"]["kind"].val();
                const auto v = Qos::parse_liveliness(std::string_view(val.str, val.len));
                topic_entry.qos.liveliness.kind = v;

                if (qos_obj["liveliness"].has_child("lease_duration_sec")) {
                    const auto val = qos_obj["liveliness"]["lease_duration_sec"].val();
                    topic_entry.qos.liveliness.lease_duration.sec = std::stod(std::string(val.str, val.len));
                }
                if (qos_obj["liveliness"].has_child("lease_duration_nanosec")) {
                    const auto val = qos_obj["liveliness"]["lease_duration_nanosec"].val();
                    topic_entry.qos.liveliness.lease_duration.nanosec = std::stod(std::string(val.str, val.len));
                }
            }
            if (qos_obj.has_child("durability") && qos_obj["durability"].is_map()) {
                const auto val = qos_obj["durability"]["kind"].val();
                auto v = Qos::parse_durability(std::string_view(val.str, val.len));
                topic_entry.qos.durability.kind = v;
            }
        }

        // NOTE(wesly): This can be simplified by storing nm directly
        auto nm = topic_entry.idl_filename + std::string("_Message");
        auto tsf = typeSupportFactory.find(nm);
        if (tsf == typeSupportFactory.end()) {
            std::cerr << "ERROR: Cannot find topic name " << nm << ". Make sure idlFileName is exist inside /idl directory!" << std::endl;
            throw std::runtime_error("Invalid topic");
        }

        auto type_name = tsf->second.createTypeSupport();
        if (DDS::RETCODE_OK != type_name->register_type(participant, "")) throw std::runtime_error("register_type failed." );

        auto topic = participant->create_topic(topic_entry.name, type_name->get_type_name(), topic_entry.qos, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);
        if (!topic) throw std::runtime_error("create_topic failed.");

        DDS::TopicQos configured_topic_qos;
        topic->get_qos(configured_topic_qos);

        // Setup Publisher
        // =====================================================
        {
            DDS::DataWriterQos writer_qos;
            publisher->get_default_datawriter_qos(writer_qos);
            writer_qos.reliability = configured_topic_qos.reliability;
            writer_qos.durability = configured_topic_qos.durability;
            writer_qos.liveliness = configured_topic_qos.liveliness;

            auto writer = publisher->create_datawriter(topic, writer_qos, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);
            if (!writer) throw std::runtime_error("create datawriter failed.");
            topic_entry.write = std::move(tsf->second.bindWriter(writer));
            topic_entry.write_string = std::move(tsf->second.bindStringWriter(writer));
            topic_entry.generate_default_json_str = std::move(tsf->second.bindGenerator(writer));
        }

        // Setup Monitor
        // =====================================================
        {
            // Only prepare what a reader needs; the reader itself is created when a section starts listening
            topic_entry.topic = DDS::Topic::_duplicate(topic);
            subscriber->get_default_datareader_qos(topic_entry.reader_qos);
            topic_entry.reader_qos.reliability = configured_topic_qos.reliability;
            topic_entry.reader_qos.durability = configured_topic_qos.durability;
            topic_entry.reader_qos.liveliness = configured_topic_qos.liveliness;
            topic_entry.bind_reader = tsf->second.bindReader;
        }

        topics.name.push_back(topic_entry.name);
        topics.idl_filename.push_back(topic_entry.idl_filename);
        topics.qos.push_back(topic_entry.qos);
        topics.write.push_back(topic_entry.write);
        topics.write_string.push_back(topic_entry.write_string);
        topics.generate_default_json_str.push_back(topic_entry.generate_default_json_str);
        topics.topic.push_back(topic_entry.topic);
        topics.reader_qos.push_back(topic_entry.reader_qos);
        topics.bind_reader.push_back(topic_entry.bind_reader);

        std::cout << "Successfully added topic : " << topic_entry.name << std::endl;
    }
    std::cout << "Sucessfully initiate all topics. App is running..." << std::endl;
    return topics;
}
