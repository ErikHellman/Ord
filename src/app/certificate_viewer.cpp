// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "certificate_viewer.h"

#include "facts.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QLocale>
#include <QMap>
#include <QSslCertificate>
#include <QSslKey>
#include <QXmlStreamReader>

#include <algorithm>

namespace ord {

namespace {

constexpr qint64 most_bytes = qint64{32} * 1024 * 1024;

QString tr(const char* text) {
    return CertificateViewer::tr(text);
}

QString date_text(const QDateTime& date) {
    return date.isValid() ? QLocale().toString(date.toLocalTime(), QLocale::LongFormat) : QString();
}

QString in_pairs(const QByteArray& bytes) {
    return QString::fromLatin1(bytes.toHex(':')).toUpper();
}

QString validity(const QDateTime& from, const QDateTime& until) {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (until.isValid() && until < now) {
        return tr("Expired on %1").arg(QLocale().toString(until.toLocalTime().date()));
    }
    if (from.isValid() && from > now) {
        return tr("Not valid before %1").arg(QLocale().toString(from.toLocalTime().date()));
    }
    return until.isValid()
               ? tr("Valid until %1").arg(QLocale().toString(until.toLocalTime().date()))
               : QString();
}

QString key_text(const QSslKey& key) {
    switch (key.algorithm()) {
    case QSsl::Rsa:
        return tr("RSA, %1 bits").arg(key.length());
    case QSsl::Ec:
        return tr("Elliptic curve, %1 bits").arg(key.length());
    case QSsl::Dsa:
        return tr("DSA, %1 bits").arg(key.length());
    case QSsl::Dh:
        return tr("Diffie-Hellman, %1 bits").arg(key.length());
    default:
        return {};
    }
}

template <typename Get>
void add_person(Facts& facts, Get get) {
    using Name = QSslCertificate::SubjectInfo;
    const auto add = [&](const QString& name, Name which) {
        facts.add(name, get(which).join(QStringLiteral(", ")));
    };
    add(tr("Name"), QSslCertificate::CommonName);
    add(tr("Organization"), QSslCertificate::Organization);
    add(tr("Unit"), QSslCertificate::OrganizationalUnitName);
    add(tr("City"), QSslCertificate::LocalityName);
    add(tr("State"), QSslCertificate::StateOrProvinceName);
    add(tr("Country"), QSslCertificate::CountryName);
    add(tr("Mail"), QSslCertificate::EmailAddress);
}

QString name_of(const QSslCertificate& certificate) {
    for (const auto which : {QSslCertificate::CommonName, QSslCertificate::Organization,
                             QSslCertificate::OrganizationalUnitName}) {
        if (const QStringList names = certificate.subjectInfo(which); !names.isEmpty()) {
            return names.first();
        }
    }
    return tr("Certificate");
}

std::optional<CertificateText> read_x509(const QByteArray& bytes) {
    const QList<QSslCertificate> all = QSslCertificate::fromData(bytes, QSsl::Der);
    if (all.isEmpty() || all.first().isNull()) {
        return std::nullopt;
    }
    const QSslCertificate& certificate = all.first();
    Facts facts;
    facts.section(tr("Belongs to"));
    add_person(facts, [&](auto which) { return certificate.subjectInfo(which); });
    QStringList names;
    const auto others = certificate.subjectAlternativeNames();
    for (const QString& name : others) {
        names += name;
    }
    names.sort();
    facts.add(tr("Also for"), names.join(QStringLiteral(", ")));
    facts.section(tr("Issued by"));
    add_person(facts, [&](auto which) { return certificate.issuerInfo(which); });
    facts.section(tr("Valid"));
    facts.add(tr("From"), date_text(certificate.effectiveDate()));
    facts.add(tr("Until"), date_text(certificate.expiryDate()));
    facts.section(tr("Details"));
    facts.add(tr("Key"), key_text(certificate.publicKey()));
    facts.add(tr("Serial number"), QString::fromLatin1(certificate.serialNumber()).toUpper());
    facts.add(tr("Version"), QString::fromLatin1(certificate.version()));
    facts.section(tr("Fingerprints"));
    facts.add(QStringLiteral("SHA-256"), in_pairs(certificate.digest(QCryptographicHash::Sha256)));
    facts.add(QStringLiteral("SHA-1"), in_pairs(certificate.digest(QCryptographicHash::Sha1)));
    QString subtitle = validity(certificate.effectiveDate(), certificate.expiryDate());
    if (certificate.isSelfSigned()) {
        subtitle += u" · " + tr("Signed by itself");
    }
    return CertificateText{
        .title = name_of(certificate), .subtitle = subtitle, .facts = facts.take()};
}

// The value at the reader: a text, a number, a date, bytes, a list or a map
QVariant read_value(QXmlStreamReader& xml, int depth) {
    const QString kind = xml.name().toString();
    if (depth > 20) {
        xml.raiseError(QStringLiteral("too deep"));
        return {};
    }
    if (kind == u"dict") {
        QVariantMap map;
        QString key;
        while (xml.readNextStartElement()) {
            if (xml.name() == u"key") {
                key = xml.readElementText();
            } else {
                map.insert(key, read_value(xml, depth + 1));
            }
        }
        return map;
    }
    if (kind == u"array") {
        QVariantList list;
        while (xml.readNextStartElement()) {
            list += read_value(xml, depth + 1);
        }
        return list;
    }
    if (kind == u"true" || kind == u"false") {
        xml.skipCurrentElement();
        return kind == u"true";
    }
    const QString text = xml.readElementText(QXmlStreamReader::SkipChildElements);
    if (kind == u"data") {
        return QByteArray::fromBase64(text.toLatin1());
    }
    if (kind == u"date") {
        return QDateTime::fromString(text, Qt::ISODate);
    }
    return text;
}

QString value_text(const QVariant& value) {
    switch (value.typeId()) {
    case QMetaType::Bool:
        return value.toBool() ? tr("Yes") : tr("No");
    case QMetaType::QVariantList: {
        QStringList parts;
        const QVariantList list = value.toList();
        for (const QVariant& each : list) {
            parts += value_text(each);
        }
        return parts.join(u'\n');
    }
    case QMetaType::QVariantMap: {
        QStringList parts;
        const QVariantMap map = value.toMap();
        for (const auto& [name, each] : map.asKeyValueRange()) {
            parts += name + u": " + value_text(each);
        }
        return parts.join(u'\n');
    }
    case QMetaType::QDateTime:
        return date_text(value.toDateTime());
    case QMetaType::QByteArray:
        return tr("%1 bytes").arg(value.toByteArray().size());
    default:
        return value.toString();
    }
}

// The signed content of a profile is a property list in XML. The signature around it stays unread.
std::optional<CertificateText> read_profile(const QByteArray& bytes) {
    const qsizetype begin = bytes.indexOf("<?xml");
    const qsizetype end = bytes.indexOf("</plist>", std::max<qsizetype>(begin, 0));
    if (begin < 0 || end < 0) {
        return std::nullopt;
    }
    QXmlStreamReader xml(bytes.sliced(begin, end + 8 - begin));
    if (!xml.readNextStartElement() || xml.name() != u"plist" || !xml.readNextStartElement()) {
        return std::nullopt;
    }
    const QVariantMap all = read_value(xml, 0).toMap();
    if (!all.contains(QStringLiteral("Entitlements")) &&
        !all.contains(QStringLiteral("DeveloperCertificates"))) {
        return std::nullopt;
    }
    const auto text = [&all](const char* key) { return value_text(all.value(QLatin1String(key))); };
    const QDateTime from = all.value(QStringLiteral("CreationDate")).toDateTime();
    const QDateTime until = all.value(QStringLiteral("ExpirationDate")).toDateTime();
    const QVariantMap rights = all.value(QStringLiteral("Entitlements")).toMap();

    Facts facts;
    facts.section(tr("App"));
    facts.add(tr("Name"), text("AppIDName"));
    const QString id = rights.value(QStringLiteral("application-identifier")).toString();
    facts.add(tr("Identifier"),
              !id.isEmpty()
                  ? id
                  : rights.value(QStringLiteral("com.apple.application-identifier")).toString());
    facts.add(tr("Platforms"), text("Platform").replace(u'\n', QStringLiteral(", ")));
    facts.section(tr("Team"));
    facts.add(tr("Name"), text("TeamName"));
    facts.add(tr("Identifier"), text("TeamIdentifier"));
    facts.section(tr("Valid"));
    facts.add(tr("From"), date_text(from));
    facts.add(tr("Until"), date_text(until));
    facts.section(tr("Details"));
    facts.add(QStringLiteral("UUID"), text("UUID"));
    if (all.value(QStringLiteral("ProvisionsAllDevices")).toBool()) {
        facts.add(tr("Devices"), tr("All"));
    } else if (all.contains(QStringLiteral("ProvisionedDevices"))) {
        facts.add(
            tr("Devices"),
            QLocale().toString(all.value(QStringLiteral("ProvisionedDevices")).toList().size()));
    }
    facts.section(tr("Entitlements"));
    for (const auto& [name, value] : rights.asKeyValueRange()) {
        facts.add(name, value_text(value));
    }
    facts.section(tr("Certificates"));
    const QVariantList certificates = all.value(QStringLiteral("DeveloperCertificates")).toList();
    for (const QVariant& each : certificates) {
        const QSslCertificate certificate(each.toByteArray(), QSsl::Der);
        if (!certificate.isNull()) {
            facts.add(name_of(certificate),
                      validity(certificate.effectiveDate(), certificate.expiryDate()));
        }
    }
    const QString name = text("Name");
    return CertificateText{.title = name.isEmpty() ? tr("Provisioning profile") : name,
                           .subtitle = tr("Provisioning profile") + u" · " + validity(from, until),
                           .facts = facts.take()};
}

} // namespace

// A sequence in the binary form of ASN.1, with a length of more than 127 bytes
bool is_certificate(std::string_view first) {
    return first.size() > 60 && first[0] == '\x30' &&
           (first[1] == '\x80' || first[1] == '\x81' || first[1] == '\x82' || first[1] == '\x83');
}

std::optional<CertificateText> read_certificate(const QByteArray& bytes) {
    auto text = read_x509(bytes);
    return text ? text : read_profile(bytes);
}

CertificateViewer::CertificateViewer(std::filesystem::path file, QObject* parent)
    : Viewer(parent), file_(std::move(file)) {
    open();
}

void CertificateViewer::open() {
    stamp_ = stamp_of(file_);
    background_.run(
        this,
        [name = file_](const std::stop_token& /*stop*/) {
            QFile file(name);
            return file.open(QIODevice::ReadOnly) ? read_certificate(file.read(most_bytes))
                                                  : std::nullopt;
        },
        [this](std::optional<CertificateText> text) {
            if (!text) {
                Q_EMIT failed({});
                return;
            }
            text_ = std::move(*text);
            Q_EMIT changed();
        });
}

void CertificateViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (now != FileStamp{} && now != stamp_) {
        open();
    }
}

} // namespace ord
