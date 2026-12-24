@echo off
chcp 65001 >nul
cd /d "%~dp0"

if not exist "mediamtx.exe" (
    echo [错误] 未找到 mediamtx.exe。
    echo 请从 MediaMTX 官方 Releases 下载 Windows amd64 压缩包，
    echo 解压后把 mediamtx.exe 放到本目录（与 mediamtx.yml 同级）再运行本脚本。
    pause
    exit /b 1
)

echo ============================================================
echo  正在启动 videocapture 直播服务器 MediaMTX ...
echo  推流地址示例: rtmp://本机IP:1935/live/test
echo  观看地址示例: http://本机IP:8888/live/test/   (HLS)
echo                http://本机IP:8889/live/test/   (WebRTC 低延迟)
echo  关闭本窗口或按 Ctrl+C 停止服务器
echo ============================================================
mediamtx.exe mediamtx.yml
echo.
echo 服务器已退出，按任意键关闭窗口...
pause >nul
