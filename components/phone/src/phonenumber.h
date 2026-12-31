#pragma once

#include <QString>

namespace PhoneNumber {

// Strip separators while preserving the user's national and international prefixes.
QString dialString(const QString &text);

// SMS addressing and contact matching retain their local formatting rules.
QString normalize(const QString &text);

// Compare two numbers using the contact matching rules.
bool same(const QString &a, const QString &b);

// What a conversation is filed under: a number in its normalized form, and a
// sender's name ("TURKCELL", "Bank-2FA") exactly as it came.
QString key(const QString &peer);

// A key as people read it: "+90 532 123 45 67" for a Turkish number; any
// other number or name as it is.
QString display(const QString &key);

} // namespace PhoneNumber
