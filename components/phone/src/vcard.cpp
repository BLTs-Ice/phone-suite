#include "vcard.h"

#include <QRegularExpression>

namespace {

// RFC 6350 3.4: backslash, comma, semicolon and newline are escaped in text.
QString unescape(const QString &value) {
    QString out;
    out.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        if (c == '\\' && i + 1 < value.size()) {
            const QChar next = value.at(++i);
            out += (next == 'n' || next == 'N') ? QChar('\n') : next;
        } else {
            out += c;
        }
    }
    return out;
}

QString escape(const QString &value) {
    QString out;
    out.reserve(value.size());
    for (const QChar c : value) {
        if (c == '\\' || c == ',' || c == ';')
            out += '\\';
        if (c == '\n')
            out += QStringLiteral("\\n");
        else if (c != '\r')
            out += c;
    }
    return out;
}

// A structured value's components (N, ADR): split on unescaped semicolons.
QStringList components(const QString &value) {
    QStringList parts;
    QString current;
    for (qsizetype i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        if (c == '\\' && i + 1 < value.size()) {
            current += c;
            current += value.at(++i);
        } else if (c == ';') {
            parts << unescape(current);
            current.clear();
        } else {
            current += c;
        }
    }
    parts << unescape(current);
    return parts;
}

struct Line {
    QString group, name, params, value;
};

// "item1.TEL;TYPE=cell:+90..." into its parts; a colon inside a quoted
// parameter value doesn't end the parameters.
bool split(const QString &line, Line &out) {
    bool quoted = false;
    qsizetype colon = -1;
    for (qsizetype i = 0; i < line.size(); ++i) {
        if (line.at(i) == '"')
            quoted = !quoted;
        else if (line.at(i) == ':' && !quoted) {
            colon = i;
            break;
        }
    }
    if (colon <= 0)
        return false;
    const QString head = line.left(colon);
    out.value = line.mid(colon + 1);
    const qsizetype semicolon = head.indexOf(';');
    QString name = semicolon < 0 ? head : head.left(semicolon);
    out.params = semicolon < 0 ? QString() : head.mid(semicolon + 1);
    const qsizetype dot = name.indexOf('.');
    out.group = dot < 0 ? QString() : name.left(dot);
    out.name = (dot < 0 ? name : name.mid(dot + 1)).toUpper();
    return true;
}

// The first TYPE that says what kind of number or address it is, lowercased:
// TYPE=cell, TYPE="work,voice", or vCard 2.1's bare TEL;CELL.
QString typeOf(const QString &params) {
    static const QStringList ignored = {"voice", "pref", "internet", "x400", "text"};
    for (const QString &param : params.split(';', Qt::SkipEmptyParts)) {
        QString key, value;
        const qsizetype eq = param.indexOf('=');
        if (eq < 0) {
            value = param;
        } else {
            key = param.left(eq).toUpper();
            if (key != QLatin1String("TYPE"))
                continue;
            value = param.mid(eq + 1);
        }
        value.remove('"');
        for (const QString &type : value.split(',', Qt::SkipEmptyParts)) {
            const QString t = type.trimmed().toLower();
            if (!ignored.contains(t))
                return t == QLatin1String("mobile") ? QStringLiteral("cell") : t;
        }
    }
    return {};
}

void fold(QString &out, const QString &line) {
    // 75 octets a line, never splitting a UTF-8 sequence.
    QByteArray rest = line.toUtf8();
    bool first = true;
    while (!rest.isEmpty()) {
        int take = qMin<int>(rest.size(), first ? 75 : 74);
        while (take < rest.size() && (uchar(rest.at(take)) & 0xc0) == 0x80)
            --take;
        out += (first ? QString() : QStringLiteral(" ")) + QString::fromUtf8(rest.left(take)) + QStringLiteral("\r\n");
        rest.remove(0, take);
        first = false;
    }
}

} // namespace

bool Contact::operator==(const Contact &o) const {
    return uid == o.uid && name == o.name && given == o.given && family == o.family && phones == o.phones
           && emails == o.emails && organization == o.organization && birthday == o.birthday && note == o.note
           && other == o.other;
}

QString Contact::displayName() const {
    if (!name.trimmed().isEmpty())
        return name.trimmed();
    const QString joined = QStringList{given, family}.join(' ').trimmed();
    if (!joined.isEmpty())
        return joined;
    if (!phones.isEmpty())
        return phones.first().value;
    if (!emails.isEmpty())
        return emails.first().value;
    return {};
}

QList<Contact> VCard::parse(const QString &text) {
    // Unfold: a line starting with a space or tab continues the one before.
    QStringList lines;
    for (const QString &raw : text.split(QRegularExpression("\r\n|\n|\r"))) {
        if ((raw.startsWith(' ') || raw.startsWith('\t')) && !lines.isEmpty())
            lines.last() += raw.mid(1);
        else if (!raw.isEmpty())
            lines << raw;
    }
    QList<Contact> cards;
    Contact card;
    bool inside = false;
    for (const QString &raw : lines) {
        Line line;
        if (!split(raw, line))
            continue;
        if (line.name == QLatin1String("BEGIN") && line.value.compare("VCARD", Qt::CaseInsensitive) == 0) {
            card = Contact();
            inside = true;
            continue;
        }
        if (!inside)
            continue;
        if (line.name == QLatin1String("END")) {
            if (!card.uid.isEmpty() || !card.displayName().isEmpty())
                cards << card;
            inside = false;
        } else if (line.name == QLatin1String("VERSION") || line.name == QLatin1String("PRODID")) {
            // Written afresh.
        } else if (line.name == QLatin1String("UID")) {
            card.uid = unescape(line.value);
        } else if (line.name == QLatin1String("FN")) {
            card.name = unescape(line.value);
        } else if (line.name == QLatin1String("N")) {
            const QStringList n = components(line.value);
            card.family = n.value(0);
            card.given = n.value(1);
            // Middle names, prefixes and suffixes are kept as the card had them.
            if (n.size() > 2 && !QStringList(n.mid(2)).join(QString()).isEmpty())
                card.other << raw;
        } else if (line.name == QLatin1String("TEL")) {
            QString value = unescape(line.value);
            if (value.startsWith(QLatin1String("tel:"), Qt::CaseInsensitive))
                value = value.mid(4);
            card.phones << Contact::Field{typeOf(line.params), value.trimmed()};
        } else if (line.name == QLatin1String("EMAIL")) {
            card.emails << Contact::Field{typeOf(line.params), unescape(line.value).trimmed()};
        } else if (line.name == QLatin1String("ORG")) {
            card.organization = components(line.value).filter(QRegularExpression("\\S")).join(", ");
        } else if (line.name == QLatin1String("BDAY")) {
            card.birthday = unescape(line.value);
        } else if (line.name == QLatin1String("NOTE")) {
            card.note = card.note.isEmpty() ? unescape(line.value) : card.note + '\n' + unescape(line.value);
        } else {
            card.other << raw;
        }
    }
    return cards;
}

QString VCard::write(const Contact &c) {
    QString out;
    fold(out, QStringLiteral("BEGIN:VCARD"));
    fold(out, QStringLiteral("VERSION:4.0"));
    if (!c.uid.isEmpty())
        fold(out, "UID:" + escape(c.uid));
    fold(out, "FN:" + escape(c.displayName()));
    // An N line the card kept whole (with middle names) stands for N.
    const bool keptN = std::any_of(c.other.cbegin(), c.other.cend(),
                                   [](const QString &l) { return l.startsWith("N:", Qt::CaseInsensitive) || l.startsWith("N;", Qt::CaseInsensitive); });
    if (!keptN && (!c.given.isEmpty() || !c.family.isEmpty()))
        fold(out, "N:" + escape(c.family) + ';' + escape(c.given) + ";;;");
    for (const Contact::Field &phone : c.phones)
        fold(out, QStringLiteral("TEL;VALUE=text") + (phone.type.isEmpty() ? QString() : ";TYPE=" + phone.type) + ':'
                      + escape(phone.value));
    for (const Contact::Field &email : c.emails)
        fold(out, QStringLiteral("EMAIL") + (email.type.isEmpty() ? QString() : ";TYPE=" + email.type) + ':'
                      + escape(email.value));
    if (!c.organization.isEmpty())
        fold(out, "ORG:" + escape(c.organization));
    if (!c.birthday.isEmpty())
        fold(out, "BDAY:" + c.birthday);
    if (!c.note.isEmpty())
        fold(out, "NOTE:" + escape(c.note));
    for (const QString &line : c.other)
        fold(out, line);
    fold(out, QStringLiteral("END:VCARD"));
    return out;
}
