#pragma once

#include "../AchievementProgress.h"
#include "../GameReports.h"
#include "../../artwork/InsiderArtworkDownload.h"
#include "modules/runtime/engine/Engine.h"
#include "modules/runtime/host/RuntimeHostDetail.h"
#include "platform/windows/PortableEnvironment.h"
#include "platform/windows/WicImage.h"
#include <algorithm>
#include <charconv>
#include <memory>
#include <utility>
#include <filesystem>
#include <gdiplus.h>
#include <wincrypt.h>

namespace kiki::native::achievements::dashboard {
using Value = json::Value;
using Object = Value::Object;
using Array = Value::Array;
using Catalogues = std::vector<Catalogue>;
using Catalogs = std::shared_ptr<const Catalogues>;

inline Value str(std::string value) { return Value(std::move(value)); }
inline Value str(const std::wstring &value) { return Value(utf8(value)); }
inline Value number(uint64_t value) { return Value(json::Number{std::to_string(value)}); }
inline uint64_t count(const Value &object, std::string_view field, uint64_t fallback = 0) {
    uint64_t result;
    const auto *value = object.find(field);
    return value && value->unsignedInteger(&result) ? result : fallback;
}
inline std::string encode(Object value) { return json::encode(Value(std::move(value)), 0); }
inline std::string localId(size_t index) { return "l" + std::to_string(index); }
inline std::string localToken(const ViewerContext &context, const std::string &uuid) {
    if (!uuid.empty()) for (size_t i = 0; i < context.players.size(); ++i)
        if (context.players[i].uuid == uuid) return localId(i);
    return {};
}
inline const PlayerChoice *local(const ViewerContext &context, const std::string &id) {
    for (size_t i = 0; i < context.players.size(); ++i)
        if (localId(i) == id) return &context.players[i];
    return nullptr;
}
inline const Catalogue *lookup(const Catalogues &catalogues, std::string_view id) {
    for (const auto &item : catalogues) if (item.gameId == id) return &item;
    return nullptr;
}
inline bool hasTrigger(const Value &entry) {
    const auto *enabled = entry.find("enabled");
    return (!enabled || enabled->boolean()) &&
        (!text(entry, "objective").empty() || !text(entry, "property").empty());
}

// This is the only result shape passed to the embedded document. Never include
// the raw IC reply, login UUID, profile ticket, player store or a filesystem path.
inline Value records(const std::vector<GameReport> &reports) {
    Array values;
    for (const auto &report : reports) {
        values.emplace_back(Array{str(report.model), str(report.state),
            str(report.state == "award" ? report.key : report.value), number(report.when),
            number(report.slot), number(report.ball)});
    }
    return Value(std::move(values));
}

inline std::string catalogMessage(const Catalogues &catalogues) {
    Array games;
    for (const auto &catalog : catalogues) {
        const auto *entries = catalog.document.find("achievements");
        if (!entries || !entries->isArray()) continue;
        Array goals;
        for (const auto &entry : entries->array()) {
            const auto display = [&](const char *field) {
                return str(achievementDisplayText(text(entry, field)));
            };
            goals.emplace_back(Array{str(text(entry, "key")), display("title"), display("description"),
                display("category"), number(count(entry, "points")), Value(hasTrigger(entry)),
                number(count(entry, "progress_max"))});
        }
        games.emplace_back(Object{{"id",str(catalog.gameId)}, {"name",str(text(catalog.document,"game_name"))},
                                  {"items",Value(std::move(goals))}});
    }
    return encode({{"type",str("catalog")},{"games",Value(std::move(games))}});
}

inline std::string dataUri(const BYTE *data, DWORD size, bool jpeg = false) {
    if (!size || !data) return {};
    constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    DWORD length = 0;
    if (!CryptBinaryToStringA(data, size, flags, nullptr, &length)) return {};
    std::string value(length, '\0');
    if (!CryptBinaryToStringA(data, size, flags, value.data(), &length)) return {};
    value.resize(length);
    return (jpeg ? "data:image/jpeg;base64," : "data:image/png;base64,") + value;
}

struct ReleaseStream {
    void operator()(IStream *value) const { if (value) value->Release(); }
};
using Stream = std::unique_ptr<IStream, ReleaseStream>;

inline std::string thumbnail(Gdiplus::Image &source, unsigned edge, bool jpeg = false) {
    const auto w = source.GetWidth(), h = source.GetHeight();
    if (!w || !h || w > 16384 || h > 16384 || uint64_t(w)*h > 64000000) return {};
    const auto scale = std::min(1.0, double(edge) / std::max(w,h));
    const auto width = std::max(1,int(w*scale)), height = std::max(1,int(h*scale));
    Gdiplus::Bitmap image(width,height,PixelFormat32bppARGB);
    {
        Gdiplus::Graphics target(&image);
        target.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if (target.DrawImage(&source,0,0,width,height) != Gdiplus::Ok) return {};
    }
    IStream *raw = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr,TRUE,&raw))) return {};
    Stream stream(raw);
    // The standard GDI+ JPEG and PNG encoders.
    const CLSID codec{jpeg ? 0x557cf401u : 0x557cf406u,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    if (image.Save(raw,&codec,nullptr) != Gdiplus::Ok) return {};
    STATSTG stat{};
    if (FAILED(raw->Stat(&stat,STATFLAG_NONAME)) || !stat.cbSize.QuadPart ||
        stat.cbSize.QuadPart > 2 * 1024 * 1024 || FAILED(raw->Seek({},STREAM_SEEK_SET,nullptr))) return {};
    std::vector<BYTE> bytes(stat.cbSize.LowPart);
    ULONG length = 0;
    if (FAILED(raw->Read(bytes.data(),stat.cbSize.LowPart,&length)) || length != stat.cbSize.LowPart) return {};
    return dataUri(bytes.data(),length,jpeg);
}

inline std::unique_ptr<Gdiplus::Bitmap> portrait(const std::string &avatar) {
    if (avatar.empty()) return {};
    constexpr unsigned side = 96;
    auto bitmap = std::make_unique<Gdiplus::Bitmap>(side,side,PixelFormat32bppARGB);
    if (bitmap->GetLastStatus() != Gdiplus::Ok) return {};
    if (avatar.size() == 49152) {
        std::vector<BYTE> pixels(side*side*4);
        DWORD length = static_cast<DWORD>(pixels.size());
        if (!CryptStringToBinaryA(avatar.data(),static_cast<DWORD>(avatar.size()),CRYPT_STRING_BASE64,
                                  pixels.data(),&length,nullptr,nullptr) || length != pixels.size()) return {};
        for (unsigned y=0;y<side;++y) for (unsigned x=0;x<side;++x) {
            const auto *p = pixels.data()+4*(y*side+x);
            bitmap->SetPixel(x,y,Gdiplus::Color(p[3],p[0],p[1],p[2]));
        }
        return bitmap;
    }
    const auto instance = GetModuleHandleW(nullptr);
    std::vector<detail::EmbeddedInsiderAvatar> gallery;
    if (!detail::embeddedInsiderAvatars(instance,&gallery)) return {};
    const auto it = std::find_if(gallery.begin(),gallery.end(),[&](const auto &item) {
        return item.name == avatar || item.name == "Kiki-"+avatar;
    });
    if (it == gallery.end()) return {};
    Stream stream(detail::openInsiderAvatarStream(instance,*it));
    if (!stream) return {};
    Gdiplus::Image source(stream.get(),FALSE);
    Gdiplus::Graphics target(bitmap.get());
    if (target.DrawImage(&source,0,0,int(side),int(side)) != Gdiplus::Ok) return {};
    return bitmap;
}

inline std::string pngImage(std::string &bytes, unsigned edge) {
    if (!insider_artwork::png(bytes)) return {};
    auto *data=reinterpret_cast<BYTE *>(bytes.data());
    const auto size=static_cast<DWORD>(bytes.size());
    if (insider_artwork::png(bytes,edge)) return dataUri(data,size);
    wic_image::Image decoded;
    if (!wic_image::decode({},&decoded,data,size)) return {};
    Gdiplus::Bitmap image(decoded.width,decoded.height,decoded.width*4,
                          PixelFormat32bppPARGB,decoded.pixels.data());
    return thumbnail(image,edge);
}

inline std::string avatarImage(const std::string &avatar, const std::wstring &root) {
    if (!root.empty() && avatar.size()<=64 && !avatar.empty() &&
        avatar.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos) {
        const auto dir = insider_artwork::directory(root,insider_artwork::Kind::Avatars);
        std::string bytes;
        if (insider_artwork::readPng(dir/(wide(avatar)+L".png"),&bytes,512))
            return pngImage(bytes,96);
    }
    auto image = portrait(avatar);
    return image ? thumbnail(*image,96) : std::string();
}

inline std::string resource(const wchar_t *id) {
    const auto instance = GetModuleHandleW(nullptr);
    const auto resource = FindResourceW(instance,id,MAKEINTRESOURCEW(10));
    if (!resource) return {};
    const auto handle = LoadResource(instance,resource);
    const auto *bytes = handle ? static_cast<const char *>(LockResource(handle)) : nullptr;
    return bytes ? std::string(bytes,SizeofResource(instance,resource)) : std::string();
}

inline std::wstring document(const std::string &theme) {
    auto page = resource(L"KIKI_IC_PAGE");
    constexpr std::string_view themeMarker = "/* KIKI_THEME */";
    const auto start = page.find(themeMarker);
    if (start == std::string::npos) return {};
    page.replace(start,themeMarker.size(),theme);
    for (const auto &[marker,id] : {std::pair{"/* KIKI_STYLE */",L"KIKI_IC_STYLE"},
                                    std::pair{"/* KIKI_SCRIPT */",L"KIKI_IC_SCRIPT"}}) {
        const auto offset = page.find(marker);
        const auto part = resource(id);
        if (offset == std::string::npos || part.empty()) return {};
        page.replace(offset,std::char_traits<char>::length(marker),part);
    }
    return wide(page);
}

struct Snapshot {
    std::string catalog;
    Object data;
    Array players;
    std::wstring warning;
};

// The roster is cabinet-local. A UUID is an input to the runtime's local
// records lookup only. A website profile is read separately by the pairing
// worker, which enforces the online preference and verifies the account.
inline Snapshot readSnapshot(const ViewerContext &context, const Catalogues &catalogues,
                             const std::wstring &path, const std::wstring &root,
                             const std::wstring &state, const std::wstring &profile,
                             bool sendCatalog, const std::atomic<bool> &cancel) {
    Snapshot snapshot;
    if (sendCatalog) snapshot.catalog = catalogMessage(catalogues);
    Array players, images;
    Object progress;
    auto uuid = context.selectedPlayer.empty() ? context.activePlayer : context.selectedPlayer;
    if (localToken(context,uuid).empty() && !context.players.empty()) uuid=context.players.front().uuid;
#ifdef KIKI_IC_MODE
    engine::Engine host;
    std::string error;
    const bool canRead = !context.players.empty() && !path.empty() && host.load(path,error);
#endif
    for (size_t i=0; i<context.players.size(); ++i) {
        if (cancel.load()) return {};
        const auto &person = context.players[i];
        snapshot.players.emplace_back(Object{
            {"id",str(localId(i))}, {"name",str(person.name)}, {"initials",str(person.initials)},
            {"image",str(avatarImage(person.avatar,root))}});
#ifdef KIKI_IC_MODE
        if (person.uuid.size()!=36 || person.uuid.find_first_not_of("0123456789abcdefABCDEF-")!=std::string::npos)
            continue;
        auto result = engine::record<kiki_host_ic_pair_state>();
        if (canRead && !host.api().ic_pair(KIKI_IC_RESULTS,person.uuid.c_str(),&result) &&
            result.state && person.uuid==result.uuid) {
            players.emplace_back(Object{{"id",str(localId(i))},{"records",records(gameReports(result.avatar))}});
        } else snapshot.warning=L"Some local scores could not be read. Check the runtime and refresh.";
#endif
    }
    if (!uuid.empty()) for (const auto &catalog : catalogues) {
        if (cancel.load()) return {};
        ProgressSnapshot saved;
        saved.read(context,catalog,uuid,&state,&profile);
        if (saved.failed) snapshot.warning=saved.progressMessage;
        if (!saved.progressLoaded) continue;
        Object values;
        for (const auto &[key,award] : saved.awards)
            values.emplace(key,Value(Array{Value(award.earned),number(award.progress),number(award.earnedUnix.value_or(0))}));
        progress.emplace(catalog.gameId,Value(std::move(values)));
    }
    for (const auto &entry : context.artwork) images.push_back(str(entry.first));
    snapshot.data.emplace("type",str("data"));
    snapshot.data.emplace("players",Value(std::move(players)));
    snapshot.data.emplace("images",Value(std::move(images)));
    snapshot.data.emplace("progress",Value(std::move(progress)));
    snapshot.data.emplace("id",str(localToken(context,uuid)));
    return snapshot;
}

using Artwork = std::map<std::wstring,std::wstring>;
// The page can only name a known model or a catalogue row, never a file,
// resource, URL, or installed game directory.
inline std::string readImage(const std::string &id, const Catalogues &catalogues,
                             const Artwork &artwork, const Library &library) {
    if (!id.compare(0,4,"art:")) {
        const auto found = artwork.find(wide(id.substr(4)));
        if (found == artwork.end()) return {};
        const std::filesystem::path path(found->second);
        if (!path.is_absolute() || path.root_name().wstring().size()!=2)
            return {};
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path,ec) ||
            std::filesystem::file_size(path,ec)>32*1024*1024 || ec) return {};
        wic_image::Image source;
        if (!wic_image::decode(found->second,&source)) return {};
        Gdiplus::Bitmap image(source.width,source.height,source.width*4,
                              PixelFormat32bppPARGB,source.pixels.data());
        if (image.GetLastStatus()==Gdiplus::Ok) return thumbnail(image,900,true);
        return {};
    }
    if (id.compare(0,6,"badge:")) return {};
    const auto colon=id.find(':',6);
    if (colon==id.npos) return {};
    const auto *catalog=lookup(catalogues,id.substr(6,colon-6));
    if (!catalog) return {};
    size_t index=0;
    const auto *end=id.data()+id.size();
    const auto parsed=std::from_chars(id.data()+colon+1,end,index);
    const auto *entries=catalog->document.find("achievements");
    if (parsed.ec!=std::errc() || parsed.ptr!=end || !entries || index>=entries->array().size()) return {};
    std::string bytes;
    return library.imageBytes(*catalog,index,&bytes) ? pngImage(bytes,256) : std::string();
}

inline std::string assetMessage(const std::string &id, const Catalogues &catalogues,
                                const Artwork &artwork, const Library &library, const std::wstring &root) {
    if (!id.compare(0,6,"stock:")) {
        const auto game=id.substr(6);
        if (!lookup(catalogues,game)) return {};
        const auto badges=insider_artwork::inspect(root,{insider_artwork::Kind::Badges,game});
        return encode({{"type",str("stock")},{"game",str(game)},{"installed",number(badges.installed)},
                       {"total",number(badges.total)}});
    }
    return encode({{"type",str("image")},{"id",str(id)},{"src",str(readImage(id,catalogues,artwork,library))}});
}
} // namespace kiki::native::achievements::dashboard
