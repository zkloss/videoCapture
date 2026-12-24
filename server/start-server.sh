#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"

if [ ! -x "./mediamtx" ]; then
    echo "[错误] 当前目录没有可执行的 mediamtx。"
    echo "请从 MediaMTX 官方 Releases 下载对应 Linux 架构的压缩包，"
    echo "解压后把 mediamtx 可执行文件放到本目录（与 mediamtx.yml 同级）并 chmod +x mediamtx。"
    exit 1
fi

echo "正在启动 videocapture 直播服务器 MediaMTX ..."
echo "推流地址示例: rtmp://服务器IP:1935/live/test"
echo "观看地址示例: http://服务器IP:8888/live/test/  (HLS)"
echo "              http://服务器IP:8889/live/test/  (WebRTC 低延迟)"
exec ./mediamtx mediamtx.yml
