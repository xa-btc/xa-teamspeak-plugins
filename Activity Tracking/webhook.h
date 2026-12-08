#pragma once
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QHttpMultiPart>
#include <windows.h>
#include <wincrypt.h>

inline QByteArray webhookSecret(QByteArray input,bool encrypt){
    if(input.isEmpty())return {};
    DATA_BLOB source{DWORD(input.size()),reinterpret_cast<BYTE*>(input.data())},output{};
    BOOL ok=encrypt?CryptProtectData(&source,L"Activity Tracking",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output)
                   :CryptUnprotectData(&source,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output);
    if(!ok)throw std::runtime_error("Windows could not access the saved Discord webhook.");
    QByteArray result(reinterpret_cast<const char*>(output.pbData),int(output.cbData));
    SecureZeroMemory(output.pbData,output.cbData);LocalFree(output.pbData);
    return result;
}
inline bool validDiscordWebhook(const QUrl& url){
    static const QRegularExpression path(R"(^/api/(?:v[0-9]+/)?webhooks/[0-9]+/[A-Za-z0-9._-]+$)");
    return url.isValid() && url.scheme()=="https" &&
        (url.host()=="discord.com" || url.host()=="discordapp.com") &&
        url.port(443)==443 && url.userInfo().isEmpty() && !url.hasQuery() && !url.hasFragment() &&
        path.match(url.path()).hasMatch();
}
inline QString activityCaption(const QString& period){
    if(period=="all")return "Activity report for all recorded time.";
    if(period=="24h")return "Activity report for the last 24 hours.";
    return "Activity report for the last "+period.chopped(1)+" days.";
}
inline QNetworkReply* postReport(QNetworkAccessManager& network,const QUrl& url,const QString& period,const QByteArray& png){
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    auto* parts=new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart metadata;
    metadata.setHeader(QNetworkRequest::ContentDispositionHeader,"form-data; name=\"payload_json\"");
    metadata.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    metadata.setBody(QJsonDocument(QJsonObject{{"content",activityCaption(period)},
        {"allowed_mentions",QJsonObject{{"parse",QJsonArray{}}}}}).toJson(QJsonDocument::Compact));
    parts->append(metadata);
    QHttpPart image;
    image.setHeader(QNetworkRequest::ContentDispositionHeader,
        QString("form-data; name=\"files[0]\"; filename=\"activity-%1.png\"").arg(period));
    image.setHeader(QNetworkRequest::ContentTypeHeader,"image/png");
    image.setBody(png);parts->append(image);
    auto* reply=network.post(request,parts);parts->setParent(reply);
    QTimer::singleShot(30000,reply,[reply]{if(reply->isRunning())reply->abort();});
    return reply;
}
