#include "smscounter.h"

#include <QList>

namespace {

// 3GPP TS 23.038's default alphabet, as telephony.GSM7 has it (its escape
// slot 0x1B is not a character), and the extension table's characters.
const QString Basic = QString::fromUtf8(
    "@£$¥èéùìòÇ\nØø\rÅåΔ_ΦΓΛΩΠΨΣΘΞÆæßÉ !\"#¤%&'()*+,-./0123456789:;<=>?"
    "¡ABCDEFGHIJKLMNOPQRSTUVWXYZÄÖÑÜ§¿abcdefghijklmnopqrstuvwxyzäöñüà");
const QString Extension = QString::fromUtf8("\f^{}\\[~]|€");

// Septets for one character (a code point), or 0 when GSM can't carry it.
int septets(char32_t c) {
    if (c > 0xFFFF)
        return 0;
    const QChar ch{char16_t(c)};
    if (Basic.contains(ch))
        return 1;
    if (Extension.contains(ch))
        return 2;
    return 0;
}

} // namespace

SmsCount countSms(const QString &text) {
    SmsCount count;
    if (text.isEmpty())
        return count;
    const QList<uint> characters = text.toUcs4();
    QList<int> costs;
    int total = 0;
    for (uint c : characters) {
        const int cost = septets(c);
        if (!cost) {
            count.unicode = true;
            break;
        }
        costs << cost;
        total += cost;
    }
    int single = 160, multi = 153;
    if (count.unicode) {
        costs.clear();
        total = 0;
        for (uint c : characters) {
            costs << (c > 0xFFFF ? 2 : 1);
            total += costs.last();
        }
        single = 70;
        multi = 67;
    }
    if (total <= single)
        return {count.unicode, 1, total, single};
    int parts = 1, used = 0;
    for (int cost : costs) {
        if (used + cost > multi) {
            ++parts;
            used = 0;
        }
        used += cost;
    }
    return {count.unicode, parts, used, multi};
}
