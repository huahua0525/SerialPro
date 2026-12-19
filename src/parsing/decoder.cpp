#include "decoder.h"
#include <google/protobuf/compiler/importer.h>
#include <google/protobuf/dynamic_message.h>
#include <google/protobuf/descriptor.pb.h>
#include <google/protobuf/io/zero_copy_stream_impl_lite.h>
#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/text_format.h>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

namespace pb = google::protobuf;
namespace {
class Schema : public pb::compiler::SourceTree, public pb::compiler::MultiFileErrorCollector {
public:
    QDir root;
    QString error;
    QList<QByteArray> files;
    pb::compiler::Importer importer{this,this};
    pb::DynamicMessageFactory factory;
    const pb::Message *prototype = nullptr;

    pb::io::ZeroCopyInputStream *Open(const std::string &filename) override
    {
        auto name = QString::fromStdString(filename);
        if (name.contains('\\') || name.contains(':') || name.contains(QChar::Null) ||
            QDir::isAbsolutePath(name) || name.split('/').contains("..")) return nullptr;
        auto path = QFileInfo(root.filePath(name)).canonicalFilePath();
        if (path.isEmpty()) {
            if (name == "nanopb.proto") path = ":/nanopb/nanopb.proto";
            else if (name.startsWith("google/protobuf/")) path = ":/schemas/" + name;
            else return nullptr;
        } else if (root.relativeFilePath(path).startsWith("../") ||
                   QDir::isAbsolutePath(root.relativeFilePath(path))) return nullptr;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > std::numeric_limits<int>::max()) return nullptr;
        files.append(file.readAll());
        return new pb::io::ArrayInputStream(files.last().constData(),int(files.last().size()));
    }

    void AddError(const std::string &file, int line, int column, const std::string &reason) override
    {
        if (!error.isEmpty()) return;
        error = QString::fromStdString(file);
        if (line >= 0) error += QString(" (%1,%2)").arg(line+1).arg(column+1);
        error += " · " + QString::fromStdString(reason);
    }
};

void collect(const pb::Descriptor *message, QStringList &names)
{
    if (message->options().map_entry()) return;
    names << QString::fromStdString(message->full_name());
    for (int i=0; i<message->nested_type_count(); ++i) collect(message->nested_type(i),names);
}

QString quotedValue(const QString &text)
{
    const auto encoded = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(encoded.constData()+1,encoded.size()-2);
}

QString numericValue(const QString &text)
{
    return text.endsWith("inf") || text.endsWith("nan") ? quotedValue(text) : text;
}

// Keep field names, integer precision and the actual wire fields of nested types.
void appendMessage(QString &out, const pb::Message &message, int depth)
{
    const auto reflection = message.GetReflection();
    std::vector<const pb::FieldDescriptor *> fields;
    reflection->ListFields(message,&fields);
    const QString indent(depth*2,' ');
    out += "{";
    bool first = true;
    for (const auto field : fields) {
        if (!first) out += ',';
        first = false;
        const auto &name = field->is_extension() ? field->full_name() : field->name();
        out += "\n" + indent + "  \"" + QString::fromStdString(name) + "\": ";
        const bool repeated = field->is_repeated();
        const int count = repeated ? reflection->FieldSize(message,field) : 1;
        if (repeated) out += '[';
        for (int i=0; i<count; ++i) {
            if (i) out += ',';
            if (repeated) out += "\n"+indent+"    ";
            if (field->cpp_type() == pb::FieldDescriptor::CPPTYPE_MESSAGE) {
                const auto &child = repeated ? reflection->GetRepeatedMessage(message,field,i)
                                             : reflection->GetMessage(message,field);
                appendMessage(out,child,depth+(repeated ? 2 : 1));
            } else if (field->cpp_type() == pb::FieldDescriptor::CPPTYPE_STRING) {
                const auto value = repeated ? reflection->GetRepeatedString(message,field,i)
                                            : reflection->GetString(message,field);
                if (field->type() == pb::FieldDescriptor::TYPE_BYTES)
                    out += '"' + QString::fromLatin1(QByteArray::fromStdString(value).toHex(' ').toUpper()) + '"';
                else out += quotedValue(QString::fromStdString(value));
            } else {
                std::string value;
                pb::TextFormat::PrintFieldValueToString(message,field,repeated ? i : -1,&value);
                const auto text = QString::fromStdString(value);
                out += field->cpp_type() == pb::FieldDescriptor::CPPTYPE_ENUM ? quotedValue(text) : numericValue(text);
            }
        }
        if (repeated) out += "\n"+indent+"  ]";
    }
    const auto &unknown = reflection->GetUnknownFields(message);
    if (!unknown.empty()) {
        std::string text;
        pb::TextFormat::PrintUnknownFieldsToString(unknown,&text);
        if (!first) out += ',';
        out += "\n"+indent+"  \"$unknown\": "+quotedValue(QString::fromStdString(text).trimmed());
        first = false;
    }
    if (!first) out += "\n"+indent;
    out += '}';
}

struct Field {
    QString name, type;
    int offset, size;
    bool little;

    template<typename T> QString number(const char *p) const
    {
        const auto value = little ? qFromLittleEndian<T>(p) : qFromBigEndian<T>(p);
        if (type.startsWith('i')) return QString::number(std::make_signed_t<T>(value));
        if constexpr (sizeof(T) == 4 || sizeof(T) == 8) {
            if (type.startsWith('f')) {
                using Float = std::conditional_t<sizeof(T)==4,float,double>;
                Float result;
                std::memcpy(&result,&value,sizeof(T));
                return QString::number(result,'g',std::numeric_limits<Float>::max_digits10);
            }
        }
        return QString::number(value);
    }

    QString read(QByteArrayView bytes) const
    {
        auto p = bytes.data()+offset;
        if (type == "hex") return QString::fromLatin1(QByteArray::fromRawData(p,size).toHex(' ').toUpper());
        if (type == "utf8") return QString::fromUtf8(p,size);
        switch (size) {
        case 1: return number<quint8>(p);
        case 2: return number<quint16>(p);
        case 4: return number<quint32>(p);
        case 8: return number<quint64>(p);
        default: Q_UNREACHABLE();
        }
    }
};
}

struct Decoder::Data {
    DecodeSettings config;
    QString error;
    QStringList messages;
    QList<Field> fields;
    QList<ByteRange> fieldRanges;
    std::unique_ptr<Schema> schema;

    void parseRules()
    {
        static const QRegularExpression rule(
            R"(^(\S+)\s+([0-9]+)\s+(?:([iu]8)|([iu](?:16|32|64)|f32|f64)(le|be)|(hex|utf8)\s+([0-9]+))$)");
        QSet<QString> names;
        int index = 0;
        for (auto line : config.rules.split('\n')) {
            ++index;
            line = line.section('#',0,0).simplified();
            if (line.isEmpty()) continue;
            const auto match = rule.match(line);
            bool ok;
            const auto offset = match.captured(2).toInt(&ok);
            const auto type = match.captured(3)+match.captured(4)+match.captured(6);
            const int size = match.captured(6).isEmpty() ? type.mid(1).toInt()/8 : match.captured(7).toInt();
            const auto name = match.captured(1);
            if (!match.hasMatch() || !ok || size <= 0 || names.contains(name)) {
                error = QString("第 %1 行规则无效或字段名重复").arg(index);
                return;
            }
            names.insert(name);
            fields.append({name,type,offset,size,match.captured(5) == "le"});
        }
        if (fields.isEmpty()) error = "请至少定义一个字段";
        QList<ByteRange> sorted;
        for (const auto &field : fields) {
            const qsizetype begin = qsizetype(config.prefix) + field.offset;
            sorted.append({begin,begin+field.size});
        }
        std::sort(sorted.begin(),sorted.end(),[](auto a, auto b) { return a.begin < b.begin; });
        for (auto span : std::as_const(sorted)) {
            if (fieldRanges.isEmpty() || span.begin > fieldRanges.last().end)
                fieldRanges.append(span);
            else fieldRanges.last().end = std::max(fieldRanges.last().end,span.end);
        }
    }

    void loadSchema()
    {
        QFileInfo file(config.path);
        if (!file.isFile()) {
            error = "请选择可读取的 .proto 文件";
            return;
        }
        schema = std::make_unique<Schema>();
        schema->root = file.canonicalPath();
        auto descriptor = schema->importer.Import(file.fileName().toStdString());
        schema->files.clear();
        if (!descriptor) {
            error = schema->error.isEmpty() ? QString("无法读取协议定义") : schema->error;
            return;
        }
        for (int i=0; i<descriptor->message_type_count(); ++i) collect(descriptor->message_type(i),messages);
        if (messages.isEmpty()) error = "文件中没有 message 定义";
        else if (!messages.contains(config.message)) error = "请选择文件中定义的根消息";
        else {
            auto type = schema->importer.pool()->FindMessageTypeByName(config.message.toStdString());
            schema->prototype = schema->factory.GetPrototype(type);
            if (!schema->prototype) error = "无法创建该消息类型";
        }
    }
};

Decoder::Decoder(const DecodeSettings &settings) : data(std::make_unique<Data>())
{
    data->config = settings;
    if (settings.prefix < 0 || settings.suffix < 0) data->error = "跳过字节数不能为负数";
    else if (settings.mode == DecodeSettings::Fields) data->parseRules();
    else if (settings.mode == DecodeSettings::Protobuf) data->loadSchema();
}

Decoder::~Decoder() = default;
QString Decoder::error() const { return data->error; }
QStringList Decoder::messages() const { return data->messages; }

bool Decoder::accepts(const QString &direction) const
{
    return data->config.mode != DecodeSettings::Off && direction != "RAW" &&
           (data->config.direction == "*" || data->config.direction == direction);
}

QString Decoder::decode(const QByteArray &packet, QList<ByteRange> *ranges) const
{
    if (ranges) ranges->clear();
    const auto &config = data->config;
    if (!data->error.isEmpty()) return "解析失败 · " + data->error;
    if (config.mode == DecodeSettings::Off) return {};
    if (qint64(config.prefix)+config.suffix > packet.size()) return "解析失败 · 包头和包尾超过报文长度";
    auto bytes = QByteArrayView(packet).sliced(config.prefix,packet.size()-config.prefix-config.suffix);
    if (config.mode == DecodeSettings::Fields) {
        QStringList result;
        for (const auto &field : data->fields) {
            if (qint64(field.offset)+field.size > bytes.size())
                return QString("解析失败 · %1 超出有效载荷范围（%2 B）").arg(field.name).arg(bytes.size());
            const auto value = field.read(bytes);
            const bool string = field.type == "hex" || field.type == "utf8";
            result << "  "+quotedValue(field.name)+": "+(string ? quotedValue(value) : numericValue(value));
        }
        if (ranges) *ranges = data->fieldRanges;
        return "{\n"+result.join(",\n")+"\n}";
    }
    if (config.delimited) {
        if (bytes.isEmpty() || bytes.size() > std::numeric_limits<int>::max())
            return "解析失败 · 无效的长度前缀报文";
        pb::io::CodedInputStream input(reinterpret_cast<const uint8_t *>(bytes.data()),int(bytes.size()));
        int length;
        if (!input.ReadVarintSizeAsInt(&length) || input.CurrentPosition() > 5 ||
            length != bytes.size()-input.CurrentPosition())
            return "解析失败 · Varint 长度前缀与消息长度不符";
        bytes = bytes.sliced(input.CurrentPosition());
    }
    auto &schema = *data->schema;
    std::unique_ptr<pb::Message> message(schema.prototype->New());
    if (bytes.size() > std::numeric_limits<int>::max() ||
        !message->ParsePartialFromArray(bytes.data(),int(bytes.size())) || !message->IsInitialized())
        return "解析失败 · 请检查 "+config.message+"、分包及首尾字节数";
    QString result = "{\n  \""+config.message+"\": ";
    appendMessage(result,*message,1);
    result += "\n}";
    if (ranges && !bytes.isEmpty()) {
        const auto end = packet.size()-config.suffix;
        ranges->append({end-bytes.size(),end});
    }
    return result;
}
