#pragma once
// Automatic discovery: finds the topics that other applications publish / subscribe in the domain,
// and prepares a DynamicData writer (plus what a reader needs) for each of them.
// Based on src/experiment.cpp. Must only be included from one .cpp.

#include <dds/DCPS/BuiltInTopicUtils.h>
#include <dds/DCPS/Discovery.h>
#include <dds/DCPS/DomainParticipantImpl.h>
#include <dds/DCPS/GuidUtils.h>
#include <dds/DCPS/JsonValueWriter.h>
#include <dds/DCPS/Marked_Default_Qos.h>
#include <dds/DCPS/Service_Participant.h>
#include <dds/DCPS/XTypes/DynamicDataFactory.h>
#include <dds/DCPS/XTypes/DynamicTypeImpl.h>
#include <dds/DCPS/XTypes/DynamicTypeSupport.h>
#include <dds/DCPS/XTypes/DynamicVwrite.h>
#include <dds/DCPS/transport/framework/TransportConfig.h>
#include <dds/DCPS/transport/framework/TransportRegistry.h>
#include <dds/DCPS/transport/rtps_udp/RtpsUdpInst.h>

#include <rapidjson/document.h>

#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

enum AutoTopicState {
    AUTO_TOPIC_WAITING_TYPE, // no endpoint has given the complete type structure yet
    AUTO_TOPIC_READY,        // writer created, readers can be created on demand
    AUTO_TOPIC_FAILED,       // creation failed, not retried
};

struct AutoTopic {
    AutoTopicState state;
    CORBA::String_var topic_name;
    CORBA::String_var type_name;
    DDS::DataWriterQos writer_qos; // copied from the endpoint so that our writer matches
    DDS::PartitionQosPolicy partition;
    int type_variants;

    // Filled once the topic is ready
    DDS::DynamicType_var type;
    DDS::DynamicDataWriter_var writer;
    DDS::Topic_var topic;
    DDS::Subscriber_var subscriber;
    DDS::DataReaderQos reader_qos;
};

// A writer or reader of another application
struct AutoEndpoint {
    DDS::BuiltinTopicKey_t key;
    CORBA::String_var topic_name;
    OpenDDS::XTypes::TypeIdentifier type_id;
};

struct Discovery {
    // Set once by main, before start_discovery
    DDS::DomainParticipantFactory_var factory;
    DDS::DomainId_t domain_id;
    OpenDDS::DCPS::GUID_t ignored_participant; 
    std::function<void()> on_change;

    // Recreated by every start_discovery (see MESSAGE_REFRESH in server.cpp)
    DDS::DomainParticipant_var participant;
    OpenDDS::DCPS::TransportInst_rch transport_instance;
    OpenDDS::DCPS::TransportConfig_rch transport_config;
    int generation = 0;

    std::mutex mutex;
    std::vector<AutoTopic> topics;

    // The built-in topic listener only wakes the discovery thread, the work is done there
    std::thread job;
    std::mutex wake_mutex;
    std::condition_variable wake;
    bool pending = true;
    bool stop = false;
};

static Discovery g_discovery;

// Checks that the type structure is complete down to its nested types. An application whose types also
// come from discovery (e.g. opendds-monitor) gives incomplete types, and using those crashes OpenDDS.
static bool dynamic_type_is_complete(DDS::DynamicType_ptr type) {
    if (CORBA::is_nil(type)) return false;
    DDS::TypeDescriptor_var descriptor;
    type->get_descriptor(descriptor);
    if (!descriptor) return false;

    switch (descriptor->kind()) {
        case OpenDDS::XTypes::TK_ALIAS:
            return dynamic_type_is_complete(descriptor->base_type());
        case OpenDDS::XTypes::TK_SEQUENCE:
        case OpenDDS::XTypes::TK_ARRAY:
            return dynamic_type_is_complete(descriptor->element_type());
        case OpenDDS::XTypes::TK_STRUCTURE:
        case OpenDDS::XTypes::TK_UNION:
            for (CORBA::ULong i = 0; i < type->get_member_count(); i++) {
                DDS::DynamicTypeMember_var member;
                DDS::MemberDescriptor_var member_descriptor;
                type->get_member_by_index(member, i);
                member->get_descriptor(member_descriptor);
                if (!dynamic_type_is_complete(member_descriptor->type())) return false;
            }
            return true;
        default:
            return true;
    }
}

// Fills a DynamicData (struct, sequence, or array) from JSON. Recursive for nested members.
// Struct members that are missing in the JSON keep their default value.
static bool json_to_dynamic_data(const rapidjson::Value& json, DDS::DynamicData_ptr data) {
    DDS::DynamicType_var data_type = data->type();
    DDS::DynamicType_var type = OpenDDS::XTypes::get_base_type(data_type);
    const DDS::TypeKind kind = type->get_kind();

    CORBA::ULong count = 0;
    DDS::DynamicType_var element_type;
    if (kind == OpenDDS::XTypes::TK_STRUCTURE) {
        if (!json.IsObject()) {
            std::cerr << "JSON must be an object {...} for struct " << CORBA::String_var(type->get_name()).in() << std::endl;
            return false;
        }
        count = type->get_member_count();
    } else {
        if (!json.IsArray()) {
            std::cerr << "JSON must be an array [...] for sequence/array" << std::endl;
            return false;
        }
        DDS::TypeDescriptor_var descriptor;
        type->get_descriptor(descriptor);
        element_type = OpenDDS::XTypes::get_base_type(descriptor->element_type());
        count = json.Size();
    }

    for (CORBA::ULong i = 0; i < count; i++) {
        DDS::MemberId id = i;
        DDS::DynamicType_var member_type = element_type;
        const rapidjson::Value* value = nullptr;
        CORBA::String_var member_name = CORBA::string_dup("element");

        if (kind == OpenDDS::XTypes::TK_STRUCTURE) {
            DDS::DynamicTypeMember_var member;
            DDS::MemberDescriptor_var member_descriptor;
            type->get_member_by_index(member, i);
            member->get_descriptor(member_descriptor);

            id = member_descriptor->id();
            member_type = OpenDDS::XTypes::get_base_type(member_descriptor->type());
            member_name = CORBA::string_dup(member_descriptor->name());

            rapidjson::Value::ConstMemberIterator found = json.FindMember(member_name.in());
            if (found == json.MemberEnd()) continue;
            value = &found->value;
        } else {
            value = &json[i];
        }

        // null means not filled (used for @optional members)
        if (value->IsNull()) continue;

        const bool is_integer = value->IsInt64() || value->IsUint64();
        const long long integer = value->IsInt64() ? value->GetInt64() : (value->IsUint64() ? (long long)value->GetUint64() : 0);

        bool json_type_ok = false;
        DDS::ReturnCode_t rc = DDS::RETCODE_OK;

        switch (member_type->get_kind()) {
            case OpenDDS::XTypes::TK_BOOLEAN:
                json_type_ok = value->IsBool();
                if (json_type_ok) rc = data->set_boolean_value(id, value->GetBool());
                break;
            case OpenDDS::XTypes::TK_BYTE:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_byte_value(id, (CORBA::Octet)integer);
                break;
            case OpenDDS::XTypes::TK_INT8:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_int8_value(id, (CORBA::Int8)integer);
                break;
            case OpenDDS::XTypes::TK_UINT8:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_uint8_value(id, (CORBA::UInt8)integer);
                break;
            case OpenDDS::XTypes::TK_INT16:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_int16_value(id, (CORBA::Short)integer);
                break;
            case OpenDDS::XTypes::TK_UINT16:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_uint16_value(id, (CORBA::UShort)integer);
                break;
            case OpenDDS::XTypes::TK_INT32:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_int32_value(id, (CORBA::Long)integer);
                break;
            case OpenDDS::XTypes::TK_UINT32:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_uint32_value(id, (CORBA::ULong)integer);
                break;
            case OpenDDS::XTypes::TK_INT64:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_int64_value(id, (CORBA::LongLong)integer);
                break;
            case OpenDDS::XTypes::TK_UINT64:
                json_type_ok = is_integer;
                if (json_type_ok) rc = data->set_uint64_value(id, (CORBA::ULongLong)integer);
                break;
            case OpenDDS::XTypes::TK_FLOAT32:
                json_type_ok = value->IsNumber();
                if (json_type_ok) rc = data->set_float32_value(id, (CORBA::Float)value->GetDouble());
                break;
            case OpenDDS::XTypes::TK_FLOAT64:
                json_type_ok = value->IsNumber();
                if (json_type_ok) rc = data->set_float64_value(id, value->GetDouble());
                break;
            case OpenDDS::XTypes::TK_CHAR8:
                json_type_ok = value->IsString() && value->GetStringLength() == 1;
                if (json_type_ok) rc = data->set_char8_value(id, value->GetString()[0]);
                break;
            case OpenDDS::XTypes::TK_STRING8:
                json_type_ok = value->IsString();
                if (json_type_ok) rc = data->set_string_value(id, value->GetString());
                break;
            case OpenDDS::XTypes::TK_ENUM:
                // An enum can be given as the literal name ("RED") or its number (0)
                if (value->IsString()) {
                    DDS::DynamicTypeMember_var literal;
                    json_type_ok = member_type->get_member_by_name(literal, value->GetString()) == DDS::RETCODE_OK;
                    if (json_type_ok) rc = data->set_int32_value(id, (CORBA::Long)literal->get_id());
                } else {
                    json_type_ok = is_integer;
                    if (json_type_ok) rc = data->set_int32_value(id, (CORBA::Long)integer);
                }
                break;
            case OpenDDS::XTypes::TK_STRUCTURE:
            case OpenDDS::XTypes::TK_SEQUENCE:
            case OpenDDS::XTypes::TK_ARRAY: {
                DDS::DynamicData_var nested = DDS::DynamicDataFactory::get_instance()->create_data(member_type);
                if (!json_to_dynamic_data(*value, nested)) {
                    std::cerr << "  inside \"" << member_name.in() << "\"" << std::endl;
                    return false;
                }
                json_type_ok = true;
                rc = data->set_complex_value(id, nested);
                break;
            }
            default:
                std::cerr << "Member type of \"" << member_name.in() << "\" is not supported yet (TypeKind "
                          << (int)member_type->get_kind() << ")" << std::endl;
                return false;
        }

        if (!json_type_ok) {
            std::cerr << "JSON value of \"" << member_name.in() << "\" does not match its type" << std::endl;
            return false;
        }
        if (rc != DDS::RETCODE_OK) {
            std::cerr << "Failed to set \"" << member_name.in() << "\": " << OpenDDS::DCPS::retcode_to_string(rc) << std::endl;
            return false;
        }
    }

    return true;
}

class DiscoveryListener : public virtual OpenDDS::DCPS::LocalObject<DDS::DataReaderListener> {
public:
    void on_data_available(DDS::DataReader_ptr) override {
        {
            std::lock_guard<std::mutex> lock(g_discovery.wake_mutex);
            g_discovery.pending = true;
        }
        g_discovery.wake.notify_one();
    }

    // Unused events
    void on_requested_deadline_missed(DDS::DataReader_ptr, const DDS::RequestedDeadlineMissedStatus &) override {}
    void on_requested_incompatible_qos(DDS::DataReader_ptr, const DDS::RequestedIncompatibleQosStatus &) override {}
    void on_sample_rejected(DDS::DataReader_ptr, const DDS::SampleRejectedStatus &) override {}
    void on_liveliness_changed(DDS::DataReader_ptr, const DDS::LivelinessChangedStatus &) override {}
    void on_subscription_matched(DDS::DataReader_ptr, const DDS::SubscriptionMatchedStatus &) override {}
    void on_sample_lost(DDS::DataReader_ptr, const DDS::SampleLostStatus &) override {}
};

static void run_discovery(DDS::PublicationBuiltinTopicDataDataReader_var publication_reader,
                          DDS::SubscriptionBuiltinTopicDataDataReader_var subscription_reader) {
    DDS::DomainParticipant_ptr participant = g_discovery.participant.in();
    OpenDDS::DCPS::DomainParticipantImpl* participant_impl = dynamic_cast<OpenDDS::DCPS::DomainParticipantImpl*>(participant);
    const DDS::DomainId_t domain_id = participant->get_domain_id();
    OpenDDS::DCPS::Discovery_rch discovery = TheServiceParticipant->get_discovery(domain_id);

    std::vector<AutoEndpoint> endpoints;
    std::vector<AutoTopic>& topics = g_discovery.topics;

    const auto add_endpoint = [&](const auto& data) {
        const OpenDDS::DCPS::GUID_t guid = OpenDDS::DCPS::bit_key_to_guid(data.key);
        if (std::memcmp(guid.guidPrefix, g_discovery.ignored_participant.guidPrefix, sizeof(guid.guidPrefix)) == 0) return;

        for (size_t i = 0; i < endpoints.size(); i++)
            if (std::memcmp(endpoints[i].key.value, data.key.value, sizeof(data.key.value)) == 0) return;

        AutoEndpoint endpoint;
        endpoint.key = data.key;
        endpoint.topic_name = data.topic_name.in();
        endpoint.type_id = participant_impl->get_type_lookup_service()->get_type_info(data.key).minimal.typeid_with_size.type_id;
        endpoints.push_back(endpoint);

        for (size_t i = 0; i < topics.size(); i++)
            if (std::strcmp(topics[i].topic_name.in(), data.topic_name.in()) == 0) return;

        AutoTopic topic;
        topic.state = AUTO_TOPIC_WAITING_TYPE;
        topic.topic_name = data.topic_name.in();
        topic.type_name = data.type_name.in();
        topic.writer_qos = TheServiceParticipant->initial_DataWriterQos();
        topic.writer_qos.reliability = data.reliability;
        topic.writer_qos.durability = data.durability;
        topic.writer_qos.deadline = data.deadline;
        topic.writer_qos.liveliness = data.liveliness;
        topic.writer_qos.ownership = data.ownership;
        topic.writer_qos.destination_order = data.destination_order;
        topic.partition = data.partition;
        topic.type_variants = 1;

        std::lock_guard<std::mutex> lock(g_discovery.mutex);
        topics.push_back(topic);
    };

    while (true) {
        {
            std::unique_lock<std::mutex> lock(g_discovery.wake_mutex);
            g_discovery.wake.wait(lock, [] { return g_discovery.pending || g_discovery.stop; });
            if (g_discovery.stop) return;
            g_discovery.pending = false;
        }

        // --------------------------------------------------------------
        // New writers and readers
        // --------------------------------------------------------------
        DDS::PublicationBuiltinTopicDataSeq publications;
        DDS::SampleInfoSeq publication_infos;
        if (publication_reader->take(publications, publication_infos, DDS::LENGTH_UNLIMITED,
                DDS::ANY_SAMPLE_STATE, DDS::ANY_VIEW_STATE, DDS::ANY_INSTANCE_STATE) == DDS::RETCODE_OK) {
            for (CORBA::ULong i = 0; i < publications.length(); i++) {
                if (publication_infos[i].valid_data) add_endpoint(publications[i]);
            }
            publication_reader->return_loan(publications, publication_infos);
        }

        DDS::SubscriptionBuiltinTopicDataSeq subscriptions;
        DDS::SampleInfoSeq subscription_infos;
        if (subscription_reader->take(subscriptions, subscription_infos, DDS::LENGTH_UNLIMITED,
                DDS::ANY_SAMPLE_STATE, DDS::ANY_VIEW_STATE, DDS::ANY_INSTANCE_STATE) == DDS::RETCODE_OK) {
            for (CORBA::ULong i = 0; i < subscriptions.length(); i++)
                if (subscription_infos[i].valid_data) add_endpoint(subscriptions[i]);
            subscription_reader->return_loan(subscriptions, subscription_infos);
        }

        bool changed = false;

        // --------------------------------------------------------------
        // Type conflicts: the endpoints of one topic normally all use the same type structure
        // --------------------------------------------------------------
        for (size_t i = 0; i < topics.size(); i++) {
            std::vector<const OpenDDS::XTypes::TypeIdentifier*> type_ids;
            for (size_t j = 0; j < endpoints.size(); j++) {
                if (std::strcmp(endpoints[j].topic_name.in(), topics[i].topic_name.in()) != 0) continue;
                if (endpoints[j].type_id.kind() == OpenDDS::XTypes::TK_NONE) continue; // endpoint did not send type information

                bool known = false;
                for (size_t k = 0; k < type_ids.size() && !known; k++) known = *type_ids[k] == endpoints[j].type_id;
                if (!known) type_ids.push_back(&endpoints[j].type_id);
            }
            const int type_variants = type_ids.empty() ? 1 : (int)type_ids.size();
            if (type_variants == topics[i].type_variants) continue;

            std::cout << "[discovery] topic " << topics[i].topic_name.in() << " is used with " << type_variants << " different type structures" << std::endl;
            std::lock_guard<std::mutex> lock(g_discovery.mutex);
            topics[i].type_variants = type_variants;
            if (topics[i].state == AUTO_TOPIC_READY) changed = true;
        }

        // --------------------------------------------------------------
        // Create the DDS entities of every topic that does not have them yet
        // --------------------------------------------------------------
        for (size_t i = 0; i < topics.size(); i++) {
            if (topics[i].state != AUTO_TOPIC_WAITING_TYPE) continue;
            const char *topic_name = topics[i].topic_name.in();
            const char *type_name = topics[i].type_name.in();

            DDS::DynamicType_var type;
            for (size_t j = 0; j < endpoints.size() && !type; j++) {
                if (std::strcmp(endpoints[j].topic_name.in(), topic_name) != 0) continue;

                OpenDDS::XTypes::TypeInformation type_information = participant_impl->get_type_lookup_service()->get_type_info(endpoints[j].key);
                if (type_information.complete.typeid_with_size.typeobject_serialized_size == 0) continue;

                OpenDDS::DCPS::TypeObjReqCond request_done;
                discovery->request_remote_complete_type_objects(
                    domain_id, participant_impl->get_id(), OpenDDS::DCPS::bit_key_to_guid(endpoints[j].key), type_information, request_done);
                if (request_done.wait() != DDS::RETCODE_OK) continue;

                DDS::DynamicType_var candidate;
                if (participant_impl->get_dynamic_type(candidate, endpoints[j].key) == DDS::RETCODE_OK && dynamic_type_is_complete(candidate))
                    type = candidate;
            }
            if (!type) continue;

            AutoTopic ready = topics[i];
            ready.state = AUTO_TOPIC_FAILED;
            ready.type = type;

            DDS::TypeSupport_var type_support = new DDS::DynamicTypeSupport(type);
            DDS::Topic_var topic;
            DDS::Publisher_var publisher;
            DDS::DataWriter_var writer;

            if (type_support->register_type(participant, type_name) != DDS::RETCODE_OK) {
                std::cerr << "[discovery] register_type failed: " << type_name << std::endl;
            } else if (!(topic = participant->create_topic(topic_name, type_name, TOPIC_QOS_DEFAULT, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK))) {
                std::cerr << "[discovery] create_topic failed: " << topic_name << std::endl;
            } else {
                // Publisher and subscriber use the partition of the endpoint, otherwise they do not match
                DDS::PublisherQos publisher_qos;
                participant->get_default_publisher_qos(publisher_qos);
                publisher_qos.partition = ready.partition;
                publisher = participant->create_publisher(publisher_qos, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);

                DDS::SubscriberQos subscriber_qos;
                participant->get_default_subscriber_qos(subscriber_qos);
                subscriber_qos.partition = ready.partition;
                ready.subscriber = participant->create_subscriber(subscriber_qos, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);

                if (publisher) writer = publisher->create_datawriter(topic, ready.writer_qos, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);
                ready.writer = DDS::DynamicDataWriter::_narrow(writer);

                if (!ready.writer || !ready.subscriber) {
                    std::cerr << "[discovery] create writer / subscriber failed: " << topic_name << std::endl;
                } else {
                    ready.topic = topic;
                    ready.reader_qos = TheServiceParticipant->initial_DataReaderQos();
                    ready.reader_qos.reliability = ready.writer_qos.reliability;
                    ready.reader_qos.durability = ready.writer_qos.durability;
                    ready.reader_qos.deadline = ready.writer_qos.deadline;
                    ready.reader_qos.liveliness = ready.writer_qos.liveliness;
                    ready.reader_qos.ownership = ready.writer_qos.ownership;
                    ready.reader_qos.destination_order = ready.writer_qos.destination_order;
                    ready.reader_qos.history.kind = DDS::KEEP_LAST_HISTORY_QOS;
                    ready.reader_qos.history.depth = 100;
                    ready.state = AUTO_TOPIC_READY;
                    changed = true;
                    std::cout << "[discovery] topic ready: " << topic_name << " (" << type_name << ")" << std::endl;
                }
            }

            std::lock_guard<std::mutex> lock(g_discovery.mutex);
            topics[i] = ready;
        }

        if (changed) g_discovery.on_change();
    }
}

static bool start_discovery() {
    g_discovery.participant = g_discovery.factory->create_participant(
        g_discovery.domain_id, PARTICIPANT_QOS_DEFAULT, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);
    if (!g_discovery.participant) return false;
    g_discovery.generation++;
    g_discovery.pending = true;
    g_discovery.stop = false;

    // An rtps_udp transport instance can only serve one participant, and the one from the config file is used by
    // the manual participant. So this participant gets its own instance, with the same multicast setting.
    OpenDDS::DCPS::TransportConfig_rch global_config = TheTransportRegistry->global_config();
    for (size_t i = 0; i < global_config->instances_.size(); i++) {
        OpenDDS::DCPS::RtpsUdpInst* configured = dynamic_cast<OpenDDS::DCPS::RtpsUdpInst*>(global_config->instances_[i].in());
        if (!configured) continue;

        char name[32];
        snprintf(name, sizeof(name), "wodds_auto_%d", g_discovery.generation);
        g_discovery.transport_instance = TheTransportRegistry->create_inst(name, "rtps_udp");
        g_discovery.transport_config = TheTransportRegistry->create_config(name);
        if (!g_discovery.transport_instance || !g_discovery.transport_config) return false;
        dynamic_cast<OpenDDS::DCPS::RtpsUdpInst*>(g_discovery.transport_instance.in())->use_multicast(configured->use_multicast());
        g_discovery.transport_config->instances_.push_back(g_discovery.transport_instance);
        TheTransportRegistry->bind_config(g_discovery.transport_config, g_discovery.participant);
        break;
    }

    DDS::Subscriber_var builtin_subscriber = g_discovery.participant->get_builtin_subscriber();
    DDS::DataReader_var publication_reader = builtin_subscriber->lookup_datareader(OpenDDS::DCPS::BUILT_IN_PUBLICATION_TOPIC);
    DDS::DataReader_var subscription_reader = builtin_subscriber->lookup_datareader(OpenDDS::DCPS::BUILT_IN_SUBSCRIPTION_TOPIC);
    if (!publication_reader || !subscription_reader) return false;

    DDS::DataReaderListener_var listener = new DiscoveryListener;
    publication_reader->set_listener(listener, DDS::DATA_AVAILABLE_STATUS);
    subscription_reader->set_listener(listener, DDS::DATA_AVAILABLE_STATUS);

    g_discovery.job = std::thread(run_discovery,
        DDS::PublicationBuiltinTopicDataDataReader::_narrow(publication_reader),
        DDS::SubscriptionBuiltinTopicDataDataReader::_narrow(subscription_reader));
    return true;
}

static void stop_discovery() {
    if (!g_discovery.participant) return;
    {
        std::lock_guard<std::mutex> lock(g_discovery.wake_mutex);
        g_discovery.stop = true;
    }
    g_discovery.wake.notify_one();
    if (g_discovery.job.joinable()) g_discovery.job.join();

    {
        std::lock_guard<std::mutex> lock(g_discovery.mutex);
        g_discovery.topics.clear();
    }
    g_discovery.participant->delete_contained_entities();
    g_discovery.factory->delete_participant(g_discovery.participant);
    g_discovery.participant = DDS::DomainParticipant_var();

    if (g_discovery.transport_config) TheTransportRegistry->remove_config(g_discovery.transport_config);
    if (g_discovery.transport_instance) TheTransportRegistry->remove_inst(g_discovery.transport_instance);
    g_discovery.transport_config.reset();
    g_discovery.transport_instance.reset();
}
