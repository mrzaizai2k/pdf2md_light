# pdf2md_light

Phần mềm Windows nhỏ gọn chuyển **PDF → Markdown**, giữ bảng biểu và số liệu. Một file `.exe` duy nhất, không cần cài Python hay thư viện gì thêm.

- Chạy trên Windows 7, 8, 10, 11 (32-bit và 64-bit)
- Nhẹ: file 100 trang, 200 bảng xong trong vài giây, tốn khoảng 50 MB RAM
- Nhận diện bảng có đường kẻ và bảng căn cột không kẻ, nối bảng kéo dài qua nhiều trang
- Bỏ đầu trang, chân trang và số trang lặp lại
- Hỗ trợ tiếng Việt (Unicode)

## Cách dùng

1. Tải `PDFsangMarkdown.exe` ở mục [Releases](../../releases).
2. Mở lên, bấm **Chọn file PDF…** hoặc kéo thả file PDF vào cửa sổ (chọn được nhiều file).
3. File `.md` cùng tên được lưu ngay cạnh file PDF.

Cũng có thể chạy từ dòng lệnh: `PDFsangMarkdown.exe file1.pdf file2.pdf`.

## Giới hạn

- PDF scan (ảnh chụp) và PDF có mật khẩu: không đọc được, phần mềm sẽ báo rõ.
- Bảng có ô gộp nhiều tầng hoặc bố cục phức tạp có thể lệch cột, nên dò lại số quan trọng.
- File chưa có chữ ký số nên Windows có thể cảnh báo lần đầu mở (**More info → Run anyway**).

## Build từ mã nguồn

Cần Linux với `gcc-mingw-w64-i686` và `g++-mingw-w64-i686`.

```bash
git clone --branch 1.26.10 --recurse-submodules https://github.com/ArtifexSoftware/mupdf.git
cd mupdf && sh ../pdf2md_light/scripts/build-mupdf.sh   # tạo ../bw/libmupdf*.a
cd ../pdf2md_light && sh scripts/bw.sh                  # tạo PDFsangMarkdown.exe
```

`cli.cpp` là bản dòng lệnh dùng để thử trên Linux.

## Cấu trúc

| File | Nội dung |
| --- | --- |
| `core.cpp`, `core.h` | Lõi chuyển PDF → Markdown: đọc chữ, nhận diện bảng, tiêu đề, danh sách |
| `gui.cpp` | Giao diện Win32 (chọn file, kéo thả, thanh tiến trình) |
| `cli.cpp` | Bản dòng lệnh để thử |
| `app.rc`, `app.ico`, `app.manifest` | Icon, thông tin phiên bản, manifest Windows |

## Giấy phép

AGPL-3.0, vì dùng thư viện [MuPDF](https://mupdf.com) của Artifex.
