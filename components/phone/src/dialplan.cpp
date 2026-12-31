#include "dialplan.h"
#include "phonenumber.h"

#include <algorithm>

namespace {
// Fixed-size values shared with numbering/src/lib.rs. An empty response
// preserves the user's dial string.
struct DialRequest {
    char region[2];
    char digits[40];
    unsigned char len;
};
struct DialResult {
    char number[16];
    unsigned char len;
};
static_assert(sizeof(DialRequest) == 43 && sizeof(DialResult) == 17);
extern "C" DialResult phone_expand_national(DialRequest);
}

void DialPlan::setCapabilities(const QJsonObject &caps) {
    // A legacy provider may already handle national numbers.
    const QJsonValue handlesNational = caps["national_dialing"];
    m_assist = handlesNational.isBool() && !handlesNational.toBool();
}

void DialPlan::simEvent(const QJsonObject &event) {
    // A ready card can replace another ready card between two updates.
    m_home.clear();
    const QString kind = event["kind"].toString();
    if ((kind != "snapshot" && kind != "state") || event["state"].toString() != "ready")
        return;
    const QString home = event["home_country"].toString();
    if (home.size() != 2)
        return;
    for (const QChar ch : home)
        if (!(ch >= 'A' && ch <= 'Z') && !(ch >= 'a' && ch <= 'z'))
            return;
    m_home = home.toUpper();
}

QString DialPlan::destination(const QString &input) const {
    const QString digits = PhoneNumber::dialString(input);
    if (!m_assist || m_home.size() != 2 || digits.isEmpty() || digits.size() > 40 ||
        digits.startsWith("00") || digits.startsWith('+') || digits.contains('*') || digits.contains('#'))
        return digits;

    DialRequest request{};
    const auto home = m_home.toLatin1();
    const auto raw = digits.toLatin1();
    std::copy(home.begin(), home.end(), request.region);
    std::copy(raw.begin(), raw.end(), request.digits);
    request.len = static_cast<unsigned char>(raw.size());
    const auto response = phone_expand_national(request);
    if (response.len > 0 && response.len <= sizeof(response.number) && response.number[0] == '+')
        return QString::fromLatin1(response.number, response.len);
    return digits;
}
