#include "phonenumber.h"

#include <QLocale>

namespace PhoneNumber {

QString dialString(const QString &text) {
    QString kept;
    for (const QChar c : text.trimmed()) {
        if (c.isDigit() || c == '*' || c == '#' || (c == '+' && kept.isEmpty()))
            kept += c;
    }
    return kept;
}

QString normalize(const QString &text) {
    const QString kept = dialString(text);
    // Service codes (*100#) and short numbers stay as they are.
    if (kept.contains('*') || kept.contains('#') || kept.startsWith('+'))
        return kept;
    if (kept.startsWith("00"))
        return '+' + kept.mid(2);
    // Turkish mobile and landline numbers have ten national digits.
    if (QLocale::system().territory() == QLocale::Turkey) {
        if (kept.size() == 11 && kept.startsWith('0'))
            return "+90" + kept.mid(1);
        if (kept.size() == 12 && kept.startsWith("90"))
            return '+' + kept;
        if (kept.size() == 10 && !kept.startsWith('0'))
            return "+90" + kept;
    }
    return kept;
}

bool same(const QString &a, const QString &b) {
    const QString x = normalize(a);
    return !x.isEmpty() && x == normalize(b);
}

QString key(const QString &peer) {
    for (const QChar c : peer) {
        if (c.isLetter())
            return peer.trimmed();
    }
    const QString number = normalize(peer);
    return number.isEmpty() ? peer.trimmed() : number;
}

QString display(const QString &key) {
    // +90 5xx xxx xx xx, the way Turkish numbers are written.
    if (key.size() == 13 && key.startsWith(QLatin1String("+90"))) {
        bool digits = true;
        for (qsizetype i = 1; i < key.size(); ++i)
            digits = digits && key.at(i).isDigit();
        if (digits)
            return QStringLiteral("+90 %1 %2 %3 %4").arg(key.mid(3, 3), key.mid(6, 3), key.mid(9, 2), key.mid(11, 2));
    }
    return key;
}

} // namespace PhoneNumber
