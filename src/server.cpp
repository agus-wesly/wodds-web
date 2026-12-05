#include <dds/DCPS/Service_Participant.h>
#include <dds/DCPS/Marked_Default_Qos.h>
#include <dds/DCPS/StaticIncludes.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "core.hpp"
#include "discovery.hpp"
#include "publish.hpp"
#include "third_party/civetweb/civetweb.h"

#define WEB_ROOT "../web/dist"
#define DEFAULT_PORT "6968"

class SampleListener;

struct Listen {
    DDS::DataReader_var reader;
    SampleListener *listener;
};

struct Session {
    mg_connection *conn = nullptr;
    std::unordered_map<int, Worker> pub_workers;
    std::unordered_map<int, Listen> listens; // section_id -> reader, only touched by this session's connection thread
};

static Topics g_topics;
static std::atomic<bool> g_stop = false;
static std::atomic<uintptr_t> g_latest_session_id = 0;

static std::mutex g_mutex;
static std::unordered_map<uintptr_t, Session> g_sessions;

// Server -> Browser
// NOTE(wesly): Enum values must match in web/src/protocol.ts
// =============================================================
enum ServerToBrowserMessageType {
    MESSAGE_TOPICS = 5,
    MESSAGE_SAMPLE = 6,
    MESSAGE_PUBLISH_STATE = 7,
    MESSAGE_ERROR = 8,
};

struct TopicInfo {
    struct Qos {
        const char *reliability;
        const char *durability;
        const char *liveliness;
        char max_blocking[32];
        char lease_duration[32];
    };
    const char *name;
    const char *idl;
    std::string default_json;
    Qos qos;
};
struct TopicsMessage       { uintptr_t session_id; std::vector<TopicInfo> topics; };
struct SampleMessage       { int section_id; int64_t timestamp; const char *samples; }; // samples = JSON array, points into a buffer owned by the caller
struct PublishStateMessage { int section_id; bool running; };
struct ErrorMessage        { int section_id; const char *message; }; // section_id -1 = not tied to a specific section
// =============================================================

static void send_topics(mg_connection *conn) {
    TopicsMessage m;
    m.session_id = (uintptr_t)mg_get_user_connection_data(conn);
    for (size_t i = 0; i < g_topics.name.size(); ++i) {
        const auto labels = Qos::make_qos_labels(g_topics.qos[i]);
        TopicInfo topic;
        topic.name = g_topics.name[i];
        topic.idl = g_topics.idl_filename[i];
        topic.default_json = g_topics.generate_default_json_str[i]();
        topic.qos.reliability = labels.reliability;
        topic.qos.durability = labels.durability;
        topic.qos.liveliness = labels.liveliness;
        Qos::format_duration(g_topics.qos[i].reliability.max_blocking_time, topic.qos.max_blocking, sizeof(topic.qos.max_blocking));
        Qos::format_duration(g_topics.qos[i].liveliness.lease_duration, topic.qos.lease_duration, sizeof(topic.qos.lease_duration));
        m.topics.push_back(topic);
    }

    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("type"); w.Int(MESSAGE_TOPICS);
    w.Key("session_id"); w.Uint64(m.session_id);
    w.Key("topics");
    w.StartArray();
    for (const TopicInfo &topic : m.topics) {
        w.StartObject();
        w.Key("name"); w.String(topic.name);
        w.Key("idl"); w.String(topic.idl);
        w.Key("default_json"); w.String(topic.default_json.c_str());
        w.Key("qos");
        w.StartObject();
        w.Key("reliability"); w.String(topic.qos.reliability);
        w.Key("durability"); w.String(topic.qos.durability);
        w.Key("liveliness"); w.String(topic.qos.liveliness);
        w.Key("max_blocking"); w.String(topic.qos.max_blocking);
        w.Key("lease_duration"); w.String(topic.qos.lease_duration);
        w.EndObject();
        w.EndObject();
    }
    w.EndArray();
    w.EndObject();
    mg_websocket_write(conn, MG_WEBSOCKET_OPCODE_TEXT, buffer.GetString(), buffer.GetSize());
}

static void send_error(mg_connection *conn, int section_id, const char *message) {
    ErrorMessage m;
    m.section_id = section_id;
    m.message = message;

    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("type"); w.Int(MESSAGE_ERROR);
    w.Key("section_id"); w.Int(m.section_id);
    w.Key("message"); w.String(m.message);
    w.EndObject();
    mg_websocket_write(conn, MG_WEBSOCKET_OPCODE_TEXT, buffer.GetString(), buffer.GetSize());
}

static void send_publish_state(mg_connection *conn, int section_id, bool running) {
    PublishStateMessage m;
    m.section_id = section_id;
    m.running = running;

    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("type"); w.Int(MESSAGE_PUBLISH_STATE);
    w.Key("section_id"); w.Int(m.section_id);
    w.Key("running"); w.Bool(m.running);
    w.EndObject();
    mg_websocket_write(conn, MG_WEBSOCKET_OPCODE_TEXT, buffer.GetString(), buffer.GetSize());
}

static int find_topic(const char *name) {
    for (size_t i = 0; i < g_topics.name.size(); ++i)
        if (std::strcmp(g_topics.name[i], name) == 0) return (int)i;
    return -1;
}

//----------------------------------
// Publisher
//----------------------------------

static void stop_worker(Worker &worker) {
    worker.running = false;
    if (worker.job.joinable()) worker.job.join();
}

static void start_publish(Session &session, int section_id, int topic, const char *json, double hz) {
    Worker &worker = session.pub_workers[section_id];
    if (worker.running) return;
    stop_worker(worker); // join the old thread that already stopped on its own

    const auto write_string = g_topics.write_string[topic];
    char error[256];
    snprintf(error, sizeof(error), "[%s] Publish failed: invalid JSON", g_topics.name[topic]);
    if (!publish_json_array_string(json, write_string)) {
        send_error(session.conn, section_id, error);
        return;
    }

    const auto delay = std::chrono::duration<double>(1.0 / hz);
    worker.running = true;
    send_publish_state(session.conn, section_id, true);
    // json is copied into a std::string because the thread outlives the WebSocket message
    worker.job = std::thread([&worker, conn = session.conn, section_id, write_string, json = std::string(json), delay, error]() {
        while (worker.running) {
            const auto wake_at = std::chrono::steady_clock::now() + delay;
            while (worker.running && std::chrono::steady_clock::now() < wake_at)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (!worker.running) return;

            if (!publish_json_array_string(json, write_string)) {
                worker.running = false;
                send_error(conn, section_id, error);
                send_publish_state(conn, section_id, false);
                return;
            }
        }
    });
}

//----------------------------------
// Subscriber
//----------------------------------

class SampleListener : public virtual OpenDDS::DCPS::LocalObject<DDS::DataReaderListener> {
public:
    std::mutex mutex;      // held while forwarding, so stop_listen can wait for a callback that is in flight
    mg_connection *conn;   // nullptr once the section stopped listening
    int section_id;
    int topic;
    std::function<bool(std::string &)> read; // takes all available samples as a JSON array; bound on the first callback

    void on_data_available(DDS::DataReader_ptr reader) override {
        std::lock_guard<std::mutex> lock(mutex);
        if (!conn) return;
        if (!read) read = g_topics.bind_reader[topic](reader);

        std::string json; // JSON array of samples
        if (!read(json)) return;

        SampleMessage m;
        m.section_id = section_id;
        m.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        m.samples = json.c_str();

        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
        w.StartObject();
        w.Key("type"); w.Int(MESSAGE_SAMPLE);
        w.Key("section_id"); w.Int(m.section_id);
        w.Key("timestamp"); w.Int64(m.timestamp);
        w.Key("samples"); w.String(m.samples);
        w.EndObject();
        mg_websocket_write(conn, MG_WEBSOCKET_OPCODE_TEXT, buffer.GetString(), buffer.GetSize());
    }

    // Unused events
    void on_requested_deadline_missed(DDS::DataReader_ptr, const DDS::RequestedDeadlineMissedStatus &) override {}
    void on_requested_incompatible_qos(DDS::DataReader_ptr, const DDS::RequestedIncompatibleQosStatus &) override {}
    void on_sample_rejected(DDS::DataReader_ptr, const DDS::SampleRejectedStatus &) override {}
    void on_liveliness_changed(DDS::DataReader_ptr, const DDS::LivelinessChangedStatus &) override {}
    void on_subscription_matched(DDS::DataReader_ptr, const DDS::SubscriptionMatchedStatus &) override {}
    void on_sample_lost(DDS::DataReader_ptr, const DDS::SampleLostStatus &) override {}
};

static void stop_listen(Listen &listen) {
    {
        std::lock_guard<std::mutex> lock(listen.listener->mutex);
        listen.listener->conn = nullptr;
        listen.listener->read = nullptr;
    }
    g_topics.subscriber->delete_datareader(listen.reader);
}

// Browser -> Server
// NOTE(wesly): Enum values must match in web/src/protocol.ts
// =============================================================
enum BrowserToServerMessageType {
    MESSAGE_PUBLISH = 0,
    MESSAGE_START_PUBLISH = 1,
    MESSAGE_STOP_PUBLISH = 2,
    MESSAGE_LISTEN = 3,
    MESSAGE_UNLISTEN = 4,
    MESSAGE_REFRESH = 9,
};
struct PublishMessage      { int section_id; const char *topic; const char *json; };
struct StartPublishMessage { int section_id; const char *topic; const char *json; double hz; };
struct StopPublishMessage  { int section_id; };
struct ListenMessage       { int section_id; const char *topic; };
struct UnlistenMessage     { int section_id; };
struct RefreshMessage      { int section_id; }; // section_id is not used
// =============================================================

//----------------------------------
// WebSocket handlers
//----------------------------------

static int on_connect(const mg_connection *conn, void *) {
    mg_set_user_connection_data(conn, (void *)++g_latest_session_id);
    return 0; // 0 = accept the connection
}

static void on_ready(mg_connection *conn, void *) {
    const uintptr_t id = (uintptr_t)mg_get_user_connection_data(conn);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_sessions[id].conn = conn;
    }
    std::cout << "[session " << id << "] connected" << std::endl;
    send_topics(conn);
}

// Message from the browser: "type" decides which struct gets filled (see the *Message structs above)
static int on_data(mg_connection *conn, int opcode, char *data, size_t len, void *) {
    if ((opcode & 0xf) != MG_WEBSOCKET_OPCODE_TEXT) return 1; // 1 = keep the connection open

    rapidjson::Document msg;
    msg.Parse(data, len);
    if (msg.HasParseError() || !msg.IsObject()
        || !msg.HasMember("type") || !msg["type"].IsInt()
        || !msg.HasMember("section_id") || !msg["section_id"].IsInt()) {
        send_error(conn, -1, "Invalid message");
        return 1;
    }
    const int section_id = msg["section_id"].GetInt();
    const bool has_topic = msg.HasMember("topic") && msg["topic"].IsString();
    const bool has_json = msg.HasMember("json") && msg["json"].IsString();
    const bool has_hz = msg.HasMember("hz") && msg["hz"].IsNumber();

    Session *session;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        session = &g_sessions.at((uintptr_t)mg_get_user_connection_data(conn));
    }

    switch (msg["type"].GetInt()) {
    case MESSAGE_PUBLISH: {
        if (!has_topic || !has_json) { send_error(conn, section_id, "Invalid message"); break; }

        PublishMessage m;
        m.section_id = section_id;
        m.topic = msg["topic"].GetString();
        m.json = msg["json"].GetString();

        const int topic = find_topic(m.topic);
        if (topic < 0) send_error(conn, m.section_id, "Unknown topic");
        else if (!publish_json_array_string(m.json, g_topics.write_string[topic])) {
            char error[256];
            snprintf(error, sizeof(error), "[%s] Publish failed: invalid JSON", g_topics.name[topic]);
            send_error(conn, m.section_id, error);
        }
        break;
    }
    case MESSAGE_START_PUBLISH: {
        if (!has_topic || !has_json || !has_hz) { send_error(conn, section_id, "Invalid message"); break; }

        StartPublishMessage m;
        m.section_id = section_id;
        m.topic = msg["topic"].GetString();
        m.json = msg["json"].GetString();
        m.hz = msg["hz"].GetDouble();

        const int topic = find_topic(m.topic);
        if (topic < 0) send_error(conn, m.section_id, "Unknown topic");
        else if (m.hz <= 0.0 || m.hz > 100.0) send_error(conn, m.section_id, "Frequency must be > 0 and <= 100 Hz");
        else start_publish(*session, m.section_id, topic, m.json, m.hz);
        break;
    }
    case MESSAGE_STOP_PUBLISH: {
        StopPublishMessage m;
        m.section_id = section_id;

        auto it = session->pub_workers.find(m.section_id);
        if (it != session->pub_workers.end()) stop_worker(it->second);
        send_publish_state(conn, m.section_id, false);
        break;
    }
    case MESSAGE_LISTEN: {
        if (!has_topic) { send_error(conn, section_id, "Invalid message"); break; }

        ListenMessage m;
        m.section_id = section_id;
        m.topic = msg["topic"].GetString();

        const int topic = find_topic(m.topic);
        if (topic < 0) { send_error(conn, m.section_id, "Unknown topic"); break; }

        // A section listens to one topic at a time: same topic = nothing to do, another topic = replace the reader
        auto it = session->listens.find(m.section_id);
        if (it != session->listens.end()) {
            if (it->second.listener->topic == topic) break;
            stop_listen(it->second);
            session->listens.erase(it);
        }

        SampleListener *listener = new SampleListener;
        listener->conn = conn;
        listener->section_id = m.section_id;
        listener->topic = topic;
        DDS::DataReaderListener_var listener_ref = listener; // drops our reference at scope exit; the reader keeps its own

        Listen listen;
        listen.listener = listener;
        listen.reader = g_topics.subscriber->create_datareader(g_topics.topic[topic], g_topics.reader_qos[topic], listener, DDS::DATA_AVAILABLE_STATUS);
        if (!listen.reader) { send_error(conn, m.section_id, "Failed to create DataReader"); break; }
        session->listens[m.section_id] = listen;
        break;
    }
    case MESSAGE_UNLISTEN: {
        UnlistenMessage m;
        m.section_id = section_id;

        auto it = session->listens.find(m.section_id);
        if (it == session->listens.end()) break;
        stop_listen(it->second);
        session->listens.erase(it);
        break;
    }
    default:
        send_error(conn, section_id, "Unknown message type");
    }
    return 1;
}

// Tab closed / connection lost: stop all jobs of this session, then remove the session
static void on_close(const mg_connection *conn, void *) {
    const uintptr_t id = (uintptr_t)mg_get_user_connection_data(conn);
    Session *session = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_sessions.find(id);
        if (it != g_sessions.end()) session = &it->second;
    }
    if (!session) return;

    for (auto &[section_id, worker] : session->pub_workers) stop_worker(worker);
    for (auto &[section_id, listen] : session->listens) stop_listen(listen);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_sessions.erase(id);
    }
    std::cout << "[session " << id << "] closed" << std::endl;
}

//----------------------------------
// Automatic discovery (/ws/auto)
// Same messages as /ws, but the topics come from discovery (discovery.hpp) instead of topics.yaml,
// and MESSAGE_TOPICS is sent again every time a new topic is discovered.
//----------------------------------

static std::unordered_map<uintptr_t, Session> g_auto_sessions; // guarded by g_mutex

// Held by every /ws/auto handler, so they run one at a time: MESSAGE_REFRESH touches the jobs of every session
static std::mutex g_auto_mutex;

static void auto_send_topics(mg_connection *conn) {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("type"); w.Int(MESSAGE_TOPICS);
    w.Key("session_id"); w.Uint64((uintptr_t)mg_get_user_connection_data(conn));
    w.Key("topics");
    w.StartArray();
    {
        std::lock_guard<std::mutex> lock(g_discovery.mutex);
        for (const AutoTopic &topic : g_discovery.topics) {
            if (topic.state != AUTO_TOPIC_READY) continue;

            rapidjson::StringBuffer default_json;
            rapidjson::Writer<rapidjson::StringBuffer> default_writer(default_json);
            OpenDDS::DCPS::JsonValueWriter<rapidjson::Writer<rapidjson::StringBuffer>> value_writer(default_writer);
            DDS::DynamicData_var example = DDS::DynamicDataFactory::get_instance()->create_data(topic.type);
            default_writer.StartArray();
            OpenDDS::DCPS::vwrite(value_writer, example);
            default_writer.EndArray();

            char max_blocking[32];
            char lease_duration[32];
            Qos::format_duration(topic.writer_qos.reliability.max_blocking_time, max_blocking, sizeof(max_blocking));
            Qos::format_duration(topic.writer_qos.liveliness.lease_duration, lease_duration, sizeof(lease_duration));

            w.StartObject();
            w.Key("name"); w.String(topic.topic_name.in());
            w.Key("idl"); w.String(topic.type_name.in()); // no IDL file here, show the type name instead
            w.Key("default_json"); w.String(default_json.GetString());
            w.Key("type_variants"); w.Int(topic.type_variants);
            w.Key("qos");
            w.StartObject();
            w.Key("reliability"); w.String(Qos::reliability_label(topic.writer_qos.reliability.kind));
            w.Key("durability"); w.String(Qos::durability_label(topic.writer_qos.durability.kind));
            w.Key("liveliness"); w.String(Qos::liveliness_label(topic.writer_qos.liveliness.kind));
            w.Key("max_blocking"); w.String(max_blocking);
            w.Key("lease_duration"); w.String(lease_duration);
            w.EndObject();
            w.EndObject();
        }
    }
    w.EndArray();
    w.EndObject();
    mg_websocket_write(conn, MG_WEBSOCKET_OPCODE_TEXT, buffer.GetString(), buffer.GetSize());
}

static void auto_broadcast_topics() {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (auto &[id, session] : g_auto_sessions) auto_send_topics(session.conn);
}

class AutoSampleListener : public SampleListener {
public:
    void on_data_available(DDS::DataReader_ptr reader) override {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (conn && !read) {
                DDS::DynamicDataReader_var dynamic_reader = DDS::DynamicDataReader::_narrow(reader);
                read = [dynamic_reader](std::string &json) -> bool {
                    DDS::DynamicDataSeq samples;
                    DDS::SampleInfoSeq infos;
                    if (dynamic_reader->take(samples, infos, DDS::LENGTH_UNLIMITED,
                            DDS::ANY_SAMPLE_STATE, DDS::ANY_VIEW_STATE, DDS::ANY_INSTANCE_STATE) != DDS::RETCODE_OK) return false;

                    rapidjson::StringBuffer buffer;
                    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
                    OpenDDS::DCPS::JsonValueWriter<rapidjson::Writer<rapidjson::StringBuffer>> value_writer(w);
                    bool has_sample = false;
                    w.StartArray();
                    for (CORBA::ULong i = 0; i < samples.length(); ++i) {
                        if (!infos[i].valid_data) continue;
                        OpenDDS::DCPS::vwrite(value_writer, samples[i]);
                        has_sample = true;
                    }
                    w.EndArray();
                    json.assign(buffer.GetString(), buffer.GetSize());
                    return has_sample;
                };
            }
        }
        SampleListener::on_data_available(reader);
    }
};

static void auto_stop_listen(Listen &listen) {
    {
        std::lock_guard<std::mutex> lock(listen.listener->mutex);
        listen.listener->conn = nullptr;
        listen.listener->read = nullptr;
    }
    DDS::Subscriber_var subscriber = listen.reader->get_subscriber();
    subscriber->delete_datareader(listen.reader);
}

static void auto_on_ready(mg_connection *conn, void *) {
    std::lock_guard<std::mutex> auto_lock(g_auto_mutex);
    const uintptr_t id = (uintptr_t)mg_get_user_connection_data(conn);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_auto_sessions[id].conn = conn;
    }
    std::cout << "[auto session " << id << "] connected" << std::endl;
    auto_send_topics(conn);
}

static int auto_on_data(mg_connection *conn, int opcode, char *data, size_t len, void *) {
    if ((opcode & 0xf) != MG_WEBSOCKET_OPCODE_TEXT) return 1; // 1 = keep the connection open

    rapidjson::Document msg;
    msg.Parse(data, len);
    if (msg.HasParseError() || !msg.IsObject()
        || !msg.HasMember("type") || !msg["type"].IsInt()
        || !msg.HasMember("section_id") || !msg["section_id"].IsInt()) {
        send_error(conn, -1, "Invalid message");
        return 1;
    }
    const int type = msg["type"].GetInt();
    const int section_id = msg["section_id"].GetInt();
    const bool has_topic = msg.HasMember("topic") && msg["topic"].IsString();
    const bool has_json = msg.HasMember("json") && msg["json"].IsString();
    const bool has_hz = msg.HasMember("hz") && msg["hz"].IsNumber();

    std::lock_guard<std::mutex> auto_lock(g_auto_mutex);
    Session *session;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        session = &g_auto_sessions.at((uintptr_t)mg_get_user_connection_data(conn));
    }

    int topic_index = -1;
    AutoTopic topic;
    if (type == MESSAGE_PUBLISH || type == MESSAGE_START_PUBLISH || type == MESSAGE_LISTEN) {
        if (!has_topic) { send_error(conn, section_id, "Invalid message"); return 1; }
        {
            std::lock_guard<std::mutex> lock(g_discovery.mutex);
            for (size_t i = 0; i < g_discovery.topics.size(); ++i) {
                if (g_discovery.topics[i].state != AUTO_TOPIC_READY) continue;
                if (std::strcmp(g_discovery.topics[i].topic_name.in(), msg["topic"].GetString()) != 0) continue;
                topic_index = (int)i;
                topic = g_discovery.topics[i];
                break;
            }
        }
        if (topic_index < 0) { send_error(conn, section_id, "Unknown topic"); return 1; }
    }

    // Publish messages: the JSON array becomes one DynamicData per element. Nothing is published unless all of them are valid.
    std::vector<DDS::DynamicData_var> samples;
    if (type == MESSAGE_PUBLISH || type == MESSAGE_START_PUBLISH) {
        if (!has_json) { send_error(conn, section_id, "Invalid message"); return 1; }

        rapidjson::Document json;
        json.Parse(msg["json"].GetString());
        bool valid = !json.HasParseError() && json.IsArray() && json.Size() > 0;
        for (rapidjson::SizeType i = 0; valid && i < json.Size(); ++i) {
            DDS::DynamicData_var sample = DDS::DynamicDataFactory::get_instance()->create_data(topic.type);
            valid = json_to_dynamic_data(json[i], sample);
            samples.push_back(sample);
        }
        if (!valid) {
            char error[256];
            snprintf(error, sizeof(error), "[%s] Publish failed: invalid JSON", topic.topic_name.in());
            send_error(conn, section_id, error);
            return 1;
        }
    }

    switch (type) {
    case MESSAGE_PUBLISH: {
        for (size_t i = 0; i < samples.size(); ++i) {
            if (topic.writer->write(samples[i], DDS::HANDLE_NIL) == DDS::RETCODE_OK) continue;
            char error[256];
            snprintf(error, sizeof(error), "[%s] Publish failed", topic.topic_name.in());
            send_error(conn, section_id, error);
            break;
        }
        break;
    }
    case MESSAGE_START_PUBLISH: {
        if (!has_hz) { send_error(conn, section_id, "Invalid message"); break; }
        const double hz = msg["hz"].GetDouble();
        if (hz <= 0.0 || hz > 100.0) { send_error(conn, section_id, "Frequency must be > 0 and <= 100 Hz"); break; }

        Worker &worker = session->pub_workers[section_id];
        if (worker.running) break;
        stop_worker(worker); // join the old thread that already stopped on its own

        const auto delay = std::chrono::duration<double>(1.0 / hz);
        worker.running = true;
        send_publish_state(conn, section_id, true);
        // The first write happens right away, then one every delay
        worker.job = std::thread([&worker, conn, section_id, writer = topic.writer, samples, delay]() {
            while (worker.running) {
                for (size_t i = 0; i < samples.size(); ++i) {
                    if (writer->write(samples[i], DDS::HANDLE_NIL) == DDS::RETCODE_OK) continue;
                    worker.running = false;
                    send_error(conn, section_id, "Publish failed");
                    send_publish_state(conn, section_id, false);
                    return;
                }
                const auto wake_at = std::chrono::steady_clock::now() + delay;
                while (worker.running && std::chrono::steady_clock::now() < wake_at)
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });
        break;
    }
    case MESSAGE_STOP_PUBLISH: {
        auto it = session->pub_workers.find(section_id);
        if (it != session->pub_workers.end()) stop_worker(it->second);
        send_publish_state(conn, section_id, false);
        break;
    }
    case MESSAGE_LISTEN: {
        // A section listens to one topic at a time: same topic = nothing to do, another topic = replace the reader
        auto it = session->listens.find(section_id);
        if (it != session->listens.end()) {
            if (it->second.listener->topic == topic_index) break;
            auto_stop_listen(it->second);
            session->listens.erase(it);
        }

        AutoSampleListener *listener = new AutoSampleListener;
        listener->conn = conn;
        listener->section_id = section_id;
        listener->topic = topic_index;
        DDS::DataReaderListener_var listener_ref = listener; // drops our reference at scope exit; the reader keeps its own

        Listen listen;
        listen.listener = listener;
        listen.reader = topic.subscriber->create_datareader(topic.topic, topic.reader_qos, listener, DDS::DATA_AVAILABLE_STATUS);
        if (!listen.reader) { send_error(conn, section_id, "Failed to create DataReader"); break; }
        session->listens[section_id] = listen;
        break;
    }
    case MESSAGE_UNLISTEN: {
        auto it = session->listens.find(section_id);
        if (it == session->listens.end()) break;
        auto_stop_listen(it->second);
        session->listens.erase(it);
        break;
    }
    case MESSAGE_REFRESH: {
        // Discovery starts from scratch with a new participant. It only finds the applications that are alive
        // right now, so the topics of an application that crashed are gone (the old participant keeps them
        // until their lease expires). Everything that uses the old participant is stopped first, for every session.
        for (auto &[id, other] : g_auto_sessions) {
            for (auto &[other_section_id, worker] : other.pub_workers) stop_worker(worker);
            for (auto &[other_section_id, listen] : other.listens) auto_stop_listen(listen);
            other.pub_workers.clear();
            other.listens.clear();
        }
        stop_discovery();
        auto_broadcast_topics(); // empty list: every browser drops its sections
        if (!start_discovery()) send_error(conn, -1, "Failed to restart discovery");
        std::cout << "[discovery] refreshed" << std::endl;
        break;
    }
    default:
        send_error(conn, section_id, "Unknown message type");
    }
    return 1;
}

static void auto_on_close(const mg_connection *conn, void *) {
    std::lock_guard<std::mutex> auto_lock(g_auto_mutex);
    const uintptr_t id = (uintptr_t)mg_get_user_connection_data(conn);
    Session *session = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_auto_sessions.find(id);
        if (it != g_auto_sessions.end()) session = &it->second;
    }
    if (!session) return;

    for (auto &[section_id, worker] : session->pub_workers) stop_worker(worker);
    for (auto &[section_id, listen] : session->listens) auto_stop_listen(listen);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_auto_sessions.erase(id);
    }
    std::cout << "[auto session " << id << "] closed" << std::endl;
}

int main(int argc, char *argv[]) {
    // Same as the GUI: with no arguments, use ../rtps.ini
    char *default_args[] = {
        const_cast<char *>("wodds-server"),
        const_cast<char *>("-DCPSConfigFile"),
        const_cast<char *>("../rtps.ini"),
    };
    if (argc <= 1) {
        argc = 3;
        argv = default_args;
    }

    DDS::DomainParticipantFactory_var dpf = TheParticipantFactoryWithArgs(argc, argv);
    auto participant = dpf->create_participant(0, PARTICIPANT_QOS_DEFAULT, nullptr, OpenDDS::DCPS::DEFAULT_STATUS_MASK);
    if (!participant) {
        std::cerr << "create_participant failed." << std::endl;
        return 1;
    }
    g_topics = load_topics(participant);
    g_discovery.factory = dpf;
    g_discovery.domain_id = participant->get_domain_id();
    g_discovery.ignored_participant = dynamic_cast<OpenDDS::DCPS::DomainParticipantImpl *>(participant)->get_id();
    g_discovery.on_change = auto_broadcast_topics;
    if (!start_discovery()) {
        std::cerr << "Failed to start automatic discovery." << std::endl;
        return 1;
    }

    const char *port = std::getenv("WODDS_PORT");
    if (!port) port = DEFAULT_PORT;

    std::vector<const char *> options = {
        "listening_ports", port,
        "websocket_timeout_ms", "30000",
        "enable_websocket_ping_pong", "yes",
        "static_file_max_age", "0", // never cache: index.html must always be the latest after a deploy
    };
    if (std::filesystem::is_directory(WEB_ROOT)) {
        options.push_back("document_root");
        options.push_back(WEB_ROOT);
    } else {
        std::cerr << "WARNING: " << WEB_ROOT << " not found, only /ws is served" << std::endl;
    }
    options.push_back(nullptr);

    mg_init_library(0);
    mg_callbacks callbacks{};
    mg_context *ctx = mg_start(&callbacks, nullptr, options.data());
    if (!ctx) {
        std::cerr << "Failed to start web server on port " << port << std::endl;
        return 1;
    }
    mg_set_websocket_handler(ctx, "/ws", on_connect, on_ready, on_data, on_close, nullptr);
    mg_set_request_handler(ctx, "/manual", [](mg_connection *conn, void *) -> int {
        mg_send_file(conn, WEB_ROOT "/index.html");
        return 200;
    }, nullptr);
    mg_set_websocket_handler(ctx, "/ws/auto", on_connect, auto_on_ready, auto_on_data, auto_on_close, nullptr);
    std::cout << "wodds-server listening on port " << port << std::endl;

    std::signal(SIGINT, [](int) { g_stop = true; });
    std::signal(SIGTERM, [](int) { g_stop = true; });
    while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(100));

    mg_stop(ctx);
    mg_exit_library();
    stop_discovery();
    participant->delete_contained_entities();
    dpf->delete_participant(participant);
    TheServiceParticipant->shutdown();
    return 0;
}
