#!/bin/sh
set -eu

# 安装「图像文字转换器」桌面入口，使其出现在文件管理器的右键「打开方式」中
application_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
desktop_dir="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$desktop_dir"
desktop_file="$desktop_dir/image-text-converter.desktop"

cat > "$desktop_file" <<EOF
[Desktop Entry]
Type=Application
Name=图像文字转换器
Name[en]=Image Text Converter
Comment=图像文字识别与转换
Exec="$application_dir/run-drawing.sh" %f
Icon=$application_dir/icon/MdiOcr.svg
Terminal=false
Categories=Graphics;Utility;
MimeType=image/png;image/jpeg;image/bmp;image/webp;image/tiff;image/gif;
StartupNotify=true
EOF

chmod +x "$desktop_file"
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$desktop_dir" >/dev/null 2>&1 || true
fi
echo "Installed desktop entry: $desktop_file"
