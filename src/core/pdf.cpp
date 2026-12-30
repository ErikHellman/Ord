// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/pdf.h"

#include "core/charset.h"
#include "core/library.h"
#include "core/utf8.h"

#include <fcntl.h>
#include <fpdf_doc.h>
#include <fpdf_formfill.h>
#include <fpdf_progressive.h>
#include <fpdf_save.h>
#include <fpdf_text.h>
#include <fpdfview.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <list>
#include <map>
#include <mutex>
#include <utility>

namespace ord {
namespace {

constexpr int most_pages = 100'000;
constexpr int most_characters = 2'000'000; // on a page
constexpr int most_links = 20'000;
constexpr std::size_t open_pages = 4;
constexpr int precision = 100; // PDFium gives places as whole numbers

std::filesystem::path& library_file() {
    static std::filesystem::path file;
    return file;
}

// PDFium has no locks of its own.
std::mutex& one_at_a_time() {
    static std::mutex mutex;
    return mutex;
}

struct Functions {
    Library library{library_file().string(), "libpdfium.so"};
// NOLINTNEXTLINE(bugprone-macro-parentheses): a name has none
#define ORD_PDF(name) decltype(::name)* name = nullptr
    ORD_PDF(FPDF_InitLibraryWithConfig);
    ORD_PDF(FPDF_LoadCustomDocument);
    ORD_PDF(FPDF_GetLastError);
    ORD_PDF(FPDF_CloseDocument);
    ORD_PDF(FPDF_GetPageCount);
    ORD_PDF(FPDF_GetPageSizeByIndexF);
    ORD_PDF(FPDF_GetDocPermissions);
    ORD_PDF(FPDF_LoadPage);
    ORD_PDF(FPDF_ClosePage);
    ORD_PDF(FPDF_GetPageWidthF);
    ORD_PDF(FPDF_GetPageHeightF);
    ORD_PDF(FPDF_PageToDevice);
    ORD_PDF(FPDFBitmap_CreateEx);
    ORD_PDF(FPDFBitmap_FillRect);
    ORD_PDF(FPDFBitmap_Destroy);
    ORD_PDF(FPDF_RenderPageBitmap_Start);
    ORD_PDF(FPDF_RenderPage_Continue);
    ORD_PDF(FPDF_RenderPage_Close);
    ORD_PDF(FPDFDOC_InitFormFillEnvironment);
    ORD_PDF(FPDFDOC_ExitFormFillEnvironment);
    ORD_PDF(FPDF_SetFormFieldHighlightAlpha);
    ORD_PDF(FPDF_FFLDraw);
    ORD_PDF(FPDFText_LoadPage);
    ORD_PDF(FPDFText_ClosePage);
    ORD_PDF(FPDFText_CountChars);
    ORD_PDF(FPDFText_GetUnicode);
    ORD_PDF(FPDFText_GetLooseCharBox);
    ORD_PDF(FPDFLink_LoadWebLinks);
    ORD_PDF(FPDFLink_CountWebLinks);
    ORD_PDF(FPDFLink_GetURL);
    ORD_PDF(FPDFLink_CountRects);
    ORD_PDF(FPDFLink_GetRect);
    ORD_PDF(FPDFLink_CloseWebLinks);
    ORD_PDF(FPDFLink_Enumerate);
    ORD_PDF(FPDFLink_GetAnnotRect);
    ORD_PDF(FPDFLink_GetDest);
    ORD_PDF(FPDFLink_GetAction);
    ORD_PDF(FPDFAction_GetType);
    ORD_PDF(FPDFAction_GetDest);
    ORD_PDF(FPDFAction_GetURIPath);
    ORD_PDF(FPDFAction_GetFilePath);
    ORD_PDF(FPDFDest_GetDestPageIndex);
    ORD_PDF(FPDFDest_GetLocationInPage);
    ORD_PDF(FPDF_SaveAsCopy);
#undef ORD_PDF

    Functions() {
#define ORD_PDF(name) library.find(name, #name)
        ORD_PDF(FPDF_InitLibraryWithConfig);
        ORD_PDF(FPDF_LoadCustomDocument);
        ORD_PDF(FPDF_GetLastError);
        ORD_PDF(FPDF_CloseDocument);
        ORD_PDF(FPDF_GetPageCount);
        ORD_PDF(FPDF_GetPageSizeByIndexF);
        ORD_PDF(FPDF_GetDocPermissions);
        ORD_PDF(FPDF_LoadPage);
        ORD_PDF(FPDF_ClosePage);
        ORD_PDF(FPDF_GetPageWidthF);
        ORD_PDF(FPDF_GetPageHeightF);
        ORD_PDF(FPDF_PageToDevice);
        ORD_PDF(FPDFBitmap_CreateEx);
        ORD_PDF(FPDFBitmap_FillRect);
        ORD_PDF(FPDFBitmap_Destroy);
        ORD_PDF(FPDF_RenderPageBitmap_Start);
        ORD_PDF(FPDF_RenderPage_Continue);
        ORD_PDF(FPDF_RenderPage_Close);
        ORD_PDF(FPDFDOC_InitFormFillEnvironment);
        ORD_PDF(FPDFDOC_ExitFormFillEnvironment);
        ORD_PDF(FPDF_SetFormFieldHighlightAlpha);
        ORD_PDF(FPDF_FFLDraw);
        ORD_PDF(FPDFText_LoadPage);
        ORD_PDF(FPDFText_ClosePage);
        ORD_PDF(FPDFText_CountChars);
        ORD_PDF(FPDFText_GetUnicode);
        ORD_PDF(FPDFText_GetLooseCharBox);
        ORD_PDF(FPDFLink_LoadWebLinks);
        ORD_PDF(FPDFLink_CountWebLinks);
        ORD_PDF(FPDFLink_GetURL);
        ORD_PDF(FPDFLink_CountRects);
        ORD_PDF(FPDFLink_GetRect);
        ORD_PDF(FPDFLink_CloseWebLinks);
        ORD_PDF(FPDFLink_Enumerate);
        ORD_PDF(FPDFLink_GetAnnotRect);
        ORD_PDF(FPDFLink_GetDest);
        ORD_PDF(FPDFLink_GetAction);
        ORD_PDF(FPDFAction_GetType);
        ORD_PDF(FPDFAction_GetDest);
        ORD_PDF(FPDFAction_GetURIPath);
        ORD_PDF(FPDFAction_GetFilePath);
        ORD_PDF(FPDFDest_GetDestPageIndex);
        ORD_PDF(FPDFDest_GetLocationInPage);
        ORD_PDF(FPDF_SaveAsCopy);
#undef ORD_PDF
        if (library) {
            FPDF_LIBRARY_CONFIG config{};
            config.version = 2; // without scripts
            FPDF_InitLibraryWithConfig(&config);
        }
    }
};

const Functions& functions() {
    static const Functions all;
    return all;
}

// Those of a file that is open for reading. A save by another program makes a new file, so this
// one stays as it is.
int read_block(void* from, unsigned long at, unsigned char* to, unsigned long size) {
    const int file = *static_cast<int*>(from);
    std::size_t done = 0;
    while (done < size) {
        const ssize_t now = pread(file, to + done, size - done, static_cast<off_t>(at + done));
        if (now <= 0) {
            return 0;
        }
        done += static_cast<std::size_t>(now);
    }
    return 1;
}

// Those of a file in memory with a change that is not saved
struct Changed {
    std::shared_ptr<const std::string> bytes;
    PdfFile::Update change;
};

int read_changed(void* from, unsigned long at, unsigned char* to, unsigned long size) {
    const auto& [bytes, change] = *static_cast<Changed*>(from);
    if (at > bytes->size() + change.added.size() ||
        size > bytes->size() + change.added.size() - at) {
        return 0;
    }
    const std::size_t here =
        at < bytes->size() ? std::min<std::size_t>(size, bytes->size() - at) : 0;
    if (here > 0) {
        std::copy_n(bytes->data() + at, here, to);
        for (const auto& [begin, length] : change.erased) {
            const std::size_t first = std::max<std::size_t>(begin, at);
            const std::size_t last = std::min<std::size_t>(begin + length, at + here);
            if (first < last) {
                std::fill_n(to + (first - at), last - first, static_cast<unsigned char>(' '));
            }
        }
    }
    if (here < size) {
        std::copy_n(change.added.data() + (at + here - bytes->size()), size - here, to + here);
    }
    return 1;
}

struct Writer : FPDF_FILEWRITE {
    std::string bytes;
};

struct Stopper : IFSDK_PAUSE {
    const std::stop_token* token = nullptr;
};

} // namespace

struct Pdf::Parts {
    struct OpenPage {
        int number;
        FPDF_PAGE page;
    };
    int file = -1;
    Changed changed; // if it is no file
    FPDF_FILEACCESS access{};
    FPDF_DOCUMENT document = nullptr;
    FPDF_FORMFILLINFO form_info{};
    FPDF_FORMHANDLE form = nullptr;
    std::list<OpenPage> pages; // the last used one is first

    Parts() = default;
    Parts(const Parts&) = delete;
    Parts& operator=(const Parts&) = delete;
    ~Parts() {
        const Functions& with = functions();
        for (const OpenPage& each : pages) {
            with.FPDF_ClosePage(each.page);
        }
        if (form != nullptr) {
            with.FPDFDOC_ExitFormFillEnvironment(form);
        }
        if (document != nullptr) {
            with.FPDF_CloseDocument(document);
        }
        if (file >= 0) {
            close(file);
        }
    }

    FPDF_PAGE page(int number) {
        const auto found = std::ranges::find(pages, number, &OpenPage::number);
        if (found != pages.end()) {
            pages.splice(pages.begin(), pages, found);
            return pages.front().page;
        }
        const Functions& with = functions();
        FPDF_PAGE page = with.FPDF_LoadPage(document, number);
        if (page != nullptr) {
            pages.push_front({.number = number, .page = page});
            if (pages.size() > open_pages) {
                with.FPDF_ClosePage(pages.back().page);
                pages.pop_back();
            }
        }
        return page;
    }
};

Pdf::Pdf(std::unique_ptr<Parts> parts) : parts_(std::move(parts)) {}

Pdf::~Pdf() {
    const std::scoped_lock lock(one_at_a_time());
    parts_.reset();
}

void Pdf::set_library(std::filesystem::path file) {
    library_file() = std::move(file);
}

std::expected<std::shared_ptr<Pdf>, Pdf::Error> Pdf::open(const std::filesystem::path& file,
                                                          const std::string& password) {
    const std::scoped_lock lock(one_at_a_time());
    const Functions& with = functions();
    if (!with.library) {
        return std::unexpected(Error::NoLibrary);
    }
    auto parts = std::make_unique<Parts>();
    parts->file = ::open(file.c_str(), O_RDONLY | O_CLOEXEC); // NOLINT(*-vararg)
    struct stat about{};
    if (parts->file < 0 || fstat(parts->file, &about) != 0) {
        return std::unexpected(Error::Damaged);
    }
    parts->access = {.m_FileLen = static_cast<unsigned long>(about.st_size),
                     .m_GetBlock = read_block,
                     .m_Param = &parts->file};
    return start(std::move(parts), password);
}

std::expected<std::shared_ptr<Pdf>, Pdf::Error> Pdf::open(std::shared_ptr<const std::string> bytes,
                                                          PdfFile::Update change) {
    const std::scoped_lock lock(one_at_a_time());
    if (!functions().library) {
        return std::unexpected(Error::NoLibrary);
    }
    auto parts = std::make_unique<Parts>();
    parts->access = {.m_FileLen = static_cast<unsigned long>(bytes->size() + change.added.size()),
                     .m_GetBlock = read_changed,
                     .m_Param = &parts->changed};
    parts->changed = {.bytes = std::move(bytes), .change = std::move(change)};
    return start(std::move(parts), {});
}

std::string Pdf::rewritten() {
    const std::scoped_lock lock(one_at_a_time());
    Writer writer;
    writer.version = 1;
    writer.WriteBlock = [](FPDF_FILEWRITE* self, const void* data, unsigned long size) -> int {
        static_cast<Writer*>(self)->bytes.append(static_cast<const char*>(data), size);
        return 1;
    };
    const bool done = functions().FPDF_SaveAsCopy(parts_->document, &writer,
                                                  FPDF_NO_INCREMENTAL | FPDF_REMOVE_SECURITY) != 0;
    return done ? std::move(writer.bytes) : std::string();
}

std::expected<std::shared_ptr<Pdf>, Pdf::Error> Pdf::start(std::unique_ptr<Parts> parts,
                                                           const std::string& password) {
    const Functions& with = functions();
    parts->document =
        with.FPDF_LoadCustomDocument(&parts->access, password.empty() ? nullptr : password.c_str());
    if (parts->document == nullptr) {
        return std::unexpected(with.FPDF_GetLastError() == FPDF_ERR_PASSWORD ? Error::NeedsPassword
                                                                             : Error::Damaged);
    }
    const int count = std::min(with.FPDF_GetPageCount(parts->document), most_pages);
    if (count <= 0) {
        return std::unexpected(Error::Damaged);
    }
    parts->form_info.version = 1;
    parts->form = with.FPDFDOC_InitFormFillEnvironment(parts->document, &parts->form_info);
    if (parts->form != nullptr) {
        with.FPDF_SetFormFieldHighlightAlpha(parts->form, 0);
    }
    std::shared_ptr<Pdf> pdf(new Pdf(std::move(parts)));
    FPDF_DOCUMENT document = pdf->parts_->document;
    pdf->may_copy_ = (with.FPDF_GetDocPermissions(document) & (1U << 4U)) != 0;
    pdf->pages_.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        FS_SIZEF size{};
        const bool known = with.FPDF_GetPageSizeByIndexF(document, i, &size) != 0 &&
                           size.width >= 1 && size.height >= 1;
        pdf->pages_.push_back(known ? Size{.width = std::min(size.width, 20'000.0F),
                                           .height = std::min(size.height, 20'000.0F)}
                                    : Size{.width = 595, .height = 842});
    }
    return pdf;
}

Pdf::Image Pdf::render(int page, double scale, int x, int y, int width, int height,
                       const std::stop_token& stop) {
    if (page < 0 || std::cmp_greater_equal(page, pages_.size()) || width <= 0 || height <= 0 ||
        width > 8192 || height > 8192) {
        return {};
    }
    const std::scoped_lock lock(one_at_a_time());
    if (stop.stop_requested()) {
        return {};
    }
    const Functions& with = functions();
    Image image{.width = width, .height = height, .pixels = {}};
    const int row = width * 4;
    image.pixels.assign(static_cast<std::size_t>(row) * static_cast<std::size_t>(height), 0xFF);
    FPDF_PAGE const handle = parts_->page(page);
    if (handle == nullptr) {
        return image; // a white page
    }
    FPDF_BITMAP const bitmap =
        with.FPDFBitmap_CreateEx(width, height, FPDFBitmap_BGRx, image.pixels.data(), row);
    if (bitmap == nullptr) {
        return image;
    }
    const Size size = pages_[static_cast<std::size_t>(page)];
    const int all_width = std::max(1, static_cast<int>(size.width * scale));
    const int all_height = std::max(1, static_cast<int>(size.height * scale));
    Stopper pause;
    pause.version = 1;
    pause.user = nullptr;
    pause.token = &stop;
    pause.NeedToPauseNow = [](IFSDK_PAUSE* self) -> FPDF_BOOL {
        return static_cast<Stopper*>(self)->token->stop_requested() ? 1 : 0;
    };
    constexpr int flags = FPDF_ANNOT;
    int state = with.FPDF_RenderPageBitmap_Start(bitmap, handle, -x, -y, all_width, all_height, 0,
                                                 flags, &pause);
    while (state == FPDF_RENDER_TOBECONTINUED && !stop.stop_requested()) {
        state = with.FPDF_RenderPage_Continue(handle, &pause);
    }
    with.FPDF_RenderPage_Close(handle);
    const bool stopped = stop.stop_requested() && state == FPDF_RENDER_TOBECONTINUED;
    if (!stopped && parts_->form != nullptr) {
        with.FPDF_FFLDraw(parts_->form, bitmap, handle, -x, -y, all_width, all_height, 0, flags);
    }
    with.FPDFBitmap_Destroy(bitmap);
    if (stopped) {
        return {};
    }
    for (std::size_t i = 3; i < image.pixels.size(); i += 4) {
        image.pixels[i] = 0xFF;
    }
    return image;
}

std::shared_ptr<const Pdf::Text> Pdf::text(int page) {
    auto result = std::make_shared<Text>();
    if (page < 0 || std::cmp_greater_equal(page, pages_.size())) {
        return result;
    }
    const std::scoped_lock lock(one_at_a_time());
    const Functions& with = functions();
    FPDF_PAGE const handle = parts_->page(page);
    FPDF_TEXTPAGE const text = handle != nullptr ? with.FPDFText_LoadPage(handle) : nullptr;
    if (handle == nullptr) {
        return result;
    }
    const Size size = pages_[static_cast<std::size_t>(page)];
    // From the coordinates of the page, which can be turned, to those of Pdf
    const auto area = [&](double left, double top, double right, double bottom) {
        std::array<int, 4> at{};
        const int width = static_cast<int>(size.width * precision);
        const int height = static_cast<int>(size.height * precision);
        with.FPDF_PageToDevice(handle, 0, 0, width, height, 0, left, top, &at[0], &at[1]);
        with.FPDF_PageToDevice(handle, 0, 0, width, height, 0, right, bottom, &at[2], &at[3]);
        const auto in_points = [](int value) { return static_cast<float>(value) / precision; };
        return Rect{.left = in_points(std::min(at[0], at[2])),
                    .top = in_points(std::min(at[1], at[3])),
                    .right = in_points(std::max(at[0], at[2])),
                    .bottom = in_points(std::max(at[1], at[3]))};
    };
    if (text != nullptr) {
        const int count = std::min(with.FPDFText_CountChars(text), most_characters);
        for (int i = 0; i < count; ++i) {
            char32_t character = with.FPDFText_GetUnicode(text, i);
            if (character == '\r' || character == 0) {
                continue;
            }
            if (character == 2 || character == 0xFFFE) { // a hyphen at the end of a line
                character = '-';
            }
            if (character > 0x10FFFF || (character >= 0xD800 && character < 0xE000)) {
                character = 0xFFFD;
            }
            FS_RECTF box{};
            const bool drawn =
                character != '\n' && with.FPDFText_GetLooseCharBox(text, i, &box) != 0;
            result->begins.push_back(static_cast<std::uint32_t>(result->text.size()));
            result->areas.push_back(drawn ? area(box.left, box.top, box.right, box.bottom)
                                          : Rect());
            utf8::append(result->text, character);
        }
    }

    int at = 0;
    FPDF_LINK link = nullptr;
    while (std::ssize(result->links) < most_links &&
           with.FPDFLink_Enumerate(handle, &at, &link) != 0) {
        FS_RECTF box{};
        if (with.FPDFLink_GetAnnotRect(link, &box) == 0) {
            continue;
        }
        Link found{.area = area(box.left, box.top, box.right, box.bottom), .target = {}};
        FPDF_DOCUMENT const document = parts_->document;
        FPDF_DEST destination = with.FPDFLink_GetDest(document, link);
        if (destination == nullptr) {
            FPDF_ACTION const action = with.FPDFLink_GetAction(link);
            const unsigned long type = with.FPDFAction_GetType(action);
            const auto string = [](unsigned long length, const auto& get) {
                std::string value(std::min(length, 65'536UL), '\0');
                get(value.data(), value.size());
                return value.substr(0, value.find('\0'));
            };
            if (type == PDFACTION_GOTO) {
                destination = with.FPDFAction_GetDest(document, action);
            } else if (type == PDFACTION_URI) {
                found.target = string(with.FPDFAction_GetURIPath(document, action, nullptr, 0),
                                      [&](char* to, std::size_t most) {
                                          with.FPDFAction_GetURIPath(document, action, to, most);
                                      });
            } else if (type == PDFACTION_REMOTEGOTO || type == PDFACTION_LAUNCH) {
                found.target = string(with.FPDFAction_GetFilePath(action, nullptr, 0),
                                      [&](char* to, std::size_t most) {
                                          with.FPDFAction_GetFilePath(action, to, most);
                                      });
            }
        }
        if (destination != nullptr) {
            found.page = with.FPDFDest_GetDestPageIndex(document, destination);
            FPDF_BOOL has_x = 0;
            FPDF_BOOL has_y = 0;
            FPDF_BOOL has_zoom = 0;
            FS_FLOAT x = 0;
            FS_FLOAT y = 0;
            FS_FLOAT zoom = 0;
            if (found.page >= 0 && std::cmp_less(found.page, pages_.size()) &&
                with.FPDFDest_GetLocationInPage(destination, &has_x, &has_y, &has_zoom, &x, &y,
                                                &zoom) != 0 &&
                has_y != 0) {
                const float height = pages_[static_cast<std::size_t>(found.page)].height;
                found.top = std::clamp(height - y, 0.0F, height);
            }
        }
        if (std::cmp_greater_equal(found.page, pages_.size())) {
            found.page = -1;
        }
        if (found.page >= 0 || (!found.target.empty() && is_utf8(found.target))) {
            result->links.push_back(std::move(found));
        }
    }
    // Addresses in the text itself
    if (text != nullptr) {
        FPDF_PAGELINK const links = with.FPDFLink_LoadWebLinks(text);
        const int count = std::min(with.FPDFLink_CountWebLinks(links), most_links);
        for (int i = 0; i < count; ++i) {
            const int length = with.FPDFLink_GetURL(links, i, nullptr, 0);
            std::vector<unsigned short> units(
                static_cast<std::size_t>(std::clamp(length, 0, 65'536)));
            with.FPDFLink_GetURL(links, i, units.data(), static_cast<int>(units.size()));
            std::string target;
            for (const unsigned short unit : units) {
                if (unit > 0x20 && (unit < 0xD800 || unit >= 0xE000)) {
                    utf8::append(target, unit);
                }
            }
            const int parts = std::min(with.FPDFLink_CountRects(links, i), 100);
            for (int j = 0; j < parts; ++j) {
                double left = 0;
                double top = 0;
                double right = 0;
                double bottom = 0;
                if (with.FPDFLink_GetRect(links, i, j, &left, &top, &right, &bottom) != 0) {
                    result->links.push_back(
                        {.area = area(left, top, right, bottom), .target = target});
                }
            }
        }
        with.FPDFLink_CloseWebLinks(links);
        with.FPDFText_ClosePage(text);
    }
    return result;
}

} // namespace ord
