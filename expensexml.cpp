#include "expensexml.h"
#include "expensetracker.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStringView>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <limits>
#include <utility>

namespace {
constexpr qint64 maxFileBytes = 8 * 1024 * 1024;
constexpr qsizetype maxEntries = 50'000;
constexpr qsizetype maxTitle = 512;
constexpr qsizetype maxCategory = 256;
constexpr qsizetype maxNote = 4096;
constexpr qint64 maxMoney = std::numeric_limits<qint64>::max();

bool xmlTextOk(QStringView text)
{
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto c = text.at(i).unicode();
        if (QChar::isHighSurrogate(c)) {
            if (++i == text.size() || !text.at(i).isLowSurrogate())
                return false;
        } else if (QChar::isLowSurrogate(c)
                   || (c < 0x20 && c != 0x09 && c != 0x0a && c != 0x0d)
                   || c == 0xfffe || c == 0xffff) {
            return false;
        }
    }
    return true;
}

bool validEntry(const Expense &entry, qint64 total)
{
    return entry.kopecks > 0 && entry.kopecks <= maxMoney - total
        && !entry.title.trimmed().isEmpty()
        && entry.title.size() <= maxTitle && xmlTextOk(entry.title)
        && entry.category.size() <= maxCategory && xmlTextOk(entry.category)
        && entry.note.size() <= maxNote && xmlTextOk(entry.note)
        && (entry.date.isNull()
            || (entry.date.isValid() && entry.date.year() >= 1 && entry.date.year() <= 9999));
}

bool readKopecks(QStringView input, qint64 &value)
{
    if (input.isEmpty() || input.size() > 19 || input.at(0) == u'0')
        return false;
    qint64 money = 0;
    for (const auto digit : input) {
        if (digit < u'0' || digit > u'9')
            return false;
        const int n = digit.unicode() - u'0';
        if (money > (maxMoney - n) / 10)
            return false;
        money = money * 10 + n;
    }
    value = money;
    return money > 0;
}

bool readDate(QStringView input, QDate &date)
{
    // Empty dates are valid only as an explicit representation of legacy rows.
    if (input.isEmpty()) {
        date = {};
        return true;
    }
    if (input.size() != 10)
        return false;
    const auto text = input.toString();
    const auto parsed = QDate::fromString(text, Qt::ISODate);
    if (!parsed.isValid() || parsed.toString(Qt::ISODate) != text)
        return false;
    date = parsed;
    return true;
}

bool plainElement(const QXmlStreamReader &xml, QStringView expectedName)
{
    return xml.name() == expectedName && xml.namespaceUri().isEmpty()
        && xml.namespaceDeclarations().isEmpty() && xml.prefix().isEmpty();
}

bool plainAttributes(const QXmlStreamAttributes &attrs)
{
    for (const auto &attr : attrs) {
        if (!attr.namespaceUri().isEmpty() || !attr.prefix().isEmpty())
            return false;
    }
    return true;
}

bool layoutToken(const QXmlStreamReader &xml)
{
    return xml.isComment() || (xml.isCharacters() && xml.isWhitespace() && !xml.isCDATA());
}

QString location(const QXmlStreamReader &xml)
{
    return QStringLiteral(" (строка %1, столбец %2)")
        .arg(xml.lineNumber()).arg(xml.columnNumber());
}

bool fail(QXmlStreamReader &xml, QString &error, const QString &message)
{
    // Do not surface arbitrary document text through parser messages.
    error = message + location(xml);
    return false;
}

bool readTextField(QXmlStreamReader &xml, QStringView field, qsizetype maximum,
                   QString &out, QString &error)
{
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isCharacters()) {
            if (xml.text().size() > maximum - out.size())
                return fail(xml, error, QStringLiteral("Текстовое поле расхода превышает лимит."));
            out.append(xml.text());
        } else if (xml.isEndElement() && plainElement(xml, field)) {
            return true;
        } else {
            return fail(xml, error, QStringLiteral("Поле расхода должно содержать только текст."));
        }
    }
    return fail(xml, error, QStringLiteral("Поле расхода не закрыто."));
}

bool readEntry(QXmlStreamReader &xml, Expense &entry, QString &error)
{
    const auto attrs = xml.attributes();
    if (attrs.size() != 2 || !plainAttributes(attrs)
        || !attrs.hasAttribute(QLatin1String("kopecks")) || !attrs.hasAttribute(QLatin1String("date"))
        || !readKopecks(attrs.value(QLatin1String("kopecks")), entry.kopecks)
        || !readDate(attrs.value(QLatin1String("date")), entry.date)) {
        return fail(xml, error, QStringLiteral("Некорректная сумма или дата расхода."));
    }

    struct TextField {
        QStringView name;
        qsizetype maximum;
        QString *destination;
        bool seen = false;
    };
    TextField fields[] = {{u"title", maxTitle, &entry.title},
                          {u"category", maxCategory, &entry.category},
                          {u"note", maxNote, &entry.note}};
    while (!xml.atEnd()) {
        xml.readNext();
        if (layoutToken(xml))
            continue;
        if (xml.isEndElement() && plainElement(xml, u"expense")) {
            for (const auto &field : fields) {
                if (!field.seen)
                    return fail(xml, error, QStringLiteral("Нет обязательного поля расхода."));
            }
            return true;
        }
        if (!xml.isStartElement() || !xml.attributes().isEmpty())
            return fail(xml, error, QStringLiteral("Некорректная структура расхода."));
        bool found = false;
        for (auto &field : fields) {
            if (plainElement(xml, field.name) && !field.seen) {
                if (!readTextField(xml, field.name, field.maximum, *field.destination, error))
                    return false;
                field.seen = true;
                found = true;
                break;
            }
        }
        if (!found)
            return fail(xml, error, QStringLiteral("Неизвестное или повторное поле расхода."));
    }
    return fail(xml, error, QStringLiteral("Запись расхода не закрыта."));
}

void writeTextField(QXmlStreamWriter &xml, const QString &name, const QString &value)
{
    xml.writeStartElement(name);
    // XML parsers normalize literal CR to LF. Preserve existing record text
    // including CR through a fixed character reference rather than a literal.
    qsizetype offset = 0;
    for (qsizetype i = value.indexOf(u'\r'); i >= 0; i = value.indexOf(u'\r', offset)) {
        if (i > offset)
            xml.writeCharacters(value.mid(offset, i - offset));
        xml.writeEntityReference(QStringLiteral("#13"));
        offset = i + 1;
    }
    if (offset < value.size())
        xml.writeCharacters(value.mid(offset));
    xml.writeEndElement();
}
}  // namespace

bool readExpenseXml(const QString &path, QList<Expense> &entries, qint64 &total,
                    QString &error)
{
    error.clear();
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Не удалось открыть XML-файл для чтения.");
        return false;
    }
    if (file.size() > maxFileBytes) {
        error = QStringLiteral("XML-файл превышает лимит 8 МиБ.");
        return false;
    }
    const auto bytes = file.read(maxFileBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > maxFileBytes || !file.atEnd()) {
        error = QStringLiteral("Не удалось прочитать XML-файл целиком или он превышает лимит 8 МиБ.");
        return false;
    }

    QXmlStreamReader xml(bytes);
    QList<Expense> parsed;
    qint64 nextTotal = 0;
    bool started = false, closed = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartDocument() || layoutToken(xml))
            continue;
        if (xml.tokenType() == QXmlStreamReader::DTD)
            return fail(xml, error, QStringLiteral("Объявления DTD и пользовательские сущности запрещены."));
        if (!started && xml.isStartElement() && plainElement(xml, u"expenses")) {
            const auto attrs = xml.attributes();
            if (attrs.size() != 1 || !plainAttributes(attrs) || attrs.value(QLatin1String("version")) != u"1")
                return fail(xml, error, QStringLiteral("Неподдерживаемая версия XML расходов."));
            started = true;
        } else if (started && !closed && xml.isStartElement() && plainElement(xml, u"expense")) {
            if (parsed.size() >= maxEntries)
                return fail(xml, error, QStringLiteral("В XML-файле больше 50 000 расходов."));
            Expense entry{};
            if (!readEntry(xml, entry, error))
                return false;
            if (!validEntry(entry, nextTotal))
                return fail(xml, error, QStringLiteral("Некорректная запись или переполнение общей суммы расходов."));
            nextTotal += entry.kopecks;
            parsed.append(std::move(entry));
        } else if (started && !closed && xml.isEndElement() && plainElement(xml, u"expenses")) {
            closed = true;
        } else if (xml.isEndDocument() && started && closed) {
            break;
        } else {
            return fail(xml, error, QStringLiteral("Некорректная структура XML расходов."));
        }
    }
    if (xml.hasError() || !started || !closed)
        return fail(xml, error, QStringLiteral("XML не завершён или содержит синтаксическую ошибку."));

    entries = std::move(parsed);
    total = nextTotal;
    return true;
}

bool writeExpenseXml(const QString &path, const QList<Expense> &entries, QString &error)
{
    error.clear();
    if (entries.size() > maxEntries) {
        error = QStringLiteral("Нельзя записать больше 50 000 расходов.");
        return false;
    }
    qint64 total = 0;
    for (const auto &entry : entries) {
        if (!validEntry(entry, total)) {
            error = QStringLiteral("Некорректная запись или переполнение общей суммы расходов.");
            return false;
        }
        total += entry.kopecks;
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("Не удалось открыть XML-файл для записи.");
        return false;
    }
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument(QStringLiteral("1.0"));
    xml.writeStartElement(QStringLiteral("expenses"));
    xml.writeAttribute(QStringLiteral("version"), QStringLiteral("1"));
    for (const auto &entry : entries) {
        xml.writeStartElement(QStringLiteral("expense"));
        xml.writeAttribute(QStringLiteral("kopecks"), QString::number(entry.kopecks));
        xml.writeAttribute(QStringLiteral("date"), entry.date.toString(Qt::ISODate));
        writeTextField(xml, QStringLiteral("title"), entry.title);
        writeTextField(xml, QStringLiteral("category"), entry.category);
        writeTextField(xml, QStringLiteral("note"), entry.note);
        xml.writeEndElement();
        if (xml.hasError() || file.pos() > maxFileBytes) {
            file.cancelWriting();
            error = QStringLiteral("XML-файл превышает лимит 8 МиБ или запись не завершена.");
            return false;
        }
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError() || file.pos() > maxFileBytes || !file.commit()) {
        error = QStringLiteral("Не удалось сохранить XML-файл целиком.");
        return false;
    }
    return true;
}
