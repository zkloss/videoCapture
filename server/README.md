# videocapture 直播服务器部署包（MediaMTX）

这个目录提供一套可以直接放在公网服务器上的流媒体服务：`videocapture` 用 RTMP 推流到服务器，观众用电脑或手机浏览器打开一个网址即可观看，不需要安装任何客户端。

```
推流端 (videocapture)                         服务器 (MediaMTX)                     观众
rtmp://服务器IP:1935/live?user=publisher&pass=...  ──► RTMP 1935 ──┬─► HLS 8888  ──► 8886 观看页输入密钥观看
   （开播自动追加 /live/<随机密钥>）                                 └─► WebRTC 8889 ─►（同一个密钥）
```

## 1. 文件说明

| 文件 | 用途 |
| --- | --- |
| `mediamtx.yml` | 服务器配置：RTMP 1935 接收推流（**推流需要账号密码认证**），HLS 8888 / WebRTC 8889 给浏览器观看 |
| `mediamtx-compose.yml` | MediaMTX 容器编排（1Panel 使用，挂载同目录 `mediamtx.yml`，含推流认证） |
| `viewer.html` | 带直播密钥输入的观看页源码 |
| `meeting.html` | 远程会议页源码（浏览器加入：观看屏幕 + 开麦 + 开摄像头 + 文字聊天） |
| `meeting-relay.js` | 远程会议轻量 WebSocket 中继（无第三方依赖，Node 18+；转发成员列表、聊天、语音和摄像头缩略图） |
| `viewer-compose.yml` | 观看页 + 会议服务容器编排（nginx：8886 观看页/WS、8887 HTTPS 会议页；另含 `vc-relay` 中继容器） |
| `default.conf` | nginx 配置：8886 提供观看页与 `/ws` 中继；8887 HTTPS 提供会议页、`/ws` 以及同源代理 MediaMTX HLS |
| `meeting-cert.pem` / `meeting-key.pem` | 会议页 HTTPS 自签证书（**不随仓库提供**，部署前自行生成，CN/SAN 填服务器公网 IP；浏览器首次打开需手动信任，生成方法见 7.1） |
| `start-server.bat` | Windows 一键启动脚本（本机直接运行 MediaMTX 时使用） |
| `start-server.sh` | Linux 一键启动脚本 |
| `mediamtx.service` | Linux systemd 守护服务示例 |
| `README.md` | 本文档 |

> 本目录不包含 MediaMTX 可执行文件（不同服务器系统和架构需要不同二进制），请按下面第 2 步下载一次放到本目录。

## 2. 服务器安装与启动

### 2.1 下载 MediaMTX

在服务器上从 MediaMTX 官方 Releases 下载对应平台压缩包（当前最新版本为 v1.22.x）：

- 项目地址：https://github.com/bluenviron/mediamtx/releases
- Windows 选 `mediamtx_*_windows_amd64.zip`
- Linux x86_64 选 `mediamtx_*_linux_amd64.tar.gz`

解压后把 `mediamtx.exe`（Windows）或 `mediamtx`（Linux）复制到本 `server` 目录，与 `mediamtx.yml` 放在一起。

### 2.2 Windows 服务器

双击 `start-server.bat` 即可启动。窗口保持打开即服务运行中。

### 2.3 Linux 服务器

手动启动：

```bash
cd server
chmod +x mediamtx start-server.sh
./start-server.sh
```

用 systemd 常驻（推荐）：

```bash
sudo useradd -r -s /usr/sbin/nologin mediamtx || true
sudo mkdir -p /opt/mediamtx
sudo cp mediamtx mediamtx.yml mediamtx.service /opt/mediamtx/
sudo chown -R mediamtx:mediamtx /opt/mediamtx
sudo cp /opt/mediamtx/mediamtx.service /etc/systemd/system/mediamtx.service
sudo systemctl daemon-reload
sudo systemctl enable --now mediamtx
sudo systemctl status mediamtx
```

### 2.4 防火墙 / 云服务器安全组

在云服务器控制台的安全组（以及系统防火墙，如 `ufw` / `firewalld`）放行以下入站规则：

| 端口 | 协议 | 用途 | 是否必须 |
| --- | --- | --- | --- |
| 1935 | TCP | `videocapture` 推流（RTMP） | 必须 |
| 8888 | TCP | 浏览器观看（HLS 网页播放器 / m3u8） | 必须 |
| 8886 | TCP | 带密钥输入的观看页（nginx 容器，同时提供 `/ws` 中继） | 使用观看页/远程会议时 |
| 8887 | TCP | HTTPS 远程会议页（麦克风/摄像头需要 HTTPS） | 使用远程会议时 |
| 8889 | TCP | 浏览器低延迟观看（WebRTC 握手） | 用 WebRTC 观看时 |
| 8189 | UDP | WebRTC 音视频媒体 | 用 WebRTC 观看时 |
| 8554 | TCP | RTSP 拉流（VLC 等） | 可选 |
| 8890 | UDP | SRT 推流/拉流 | 可选 |
| 9997 | TCP | 管理 API | **不要对公网开放**（配置已限制为本机 127.0.0.1） |

Linux 示例：

```bash
sudo ufw allow 1935/tcp
sudo ufw allow 8888/tcp
sudo ufw allow 8889/tcp
sudo ufw allow 8189/udp
```

### 2.5 1Panel Docker 部署（当前服务器使用方式）

1. **MediaMTX（含推流认证）**：
   - 1Panel 左侧「文件」进入 `/opt/1panel/docker/compose/mediamtx/`（也可点编排列表里 `mediamtx` 的「编排目录」文件夹图标进入），上传本目录的 `mediamtx.yml`（覆盖同名文件）；
   - 1Panel「编排」→ `mediamtx` →「编辑」→ 用本目录 `mediamtx-compose.yml` 的全部内容替换 →「确认」。新编排会把同目录 `mediamtx.yml` 只读挂载到容器 `/mediamtx.yml`。
   - 注意：MediaMTX 官方 Docker 镜像是最小化镜像，没有 `/bin/sh`，不能用 shell 命令现场生成配置，必须用文件挂载。
2. **观看页**：1Panel「编排」→「创建编排」，文件夹名 `viewer`，粘贴 `viewer-compose.yml`；进入 `/opt/1panel/docker/compose/viewer/` 把 `viewer.html` 上传并重命名为 `index.html`；确认容器运行。以后更新观看页只需替换 `index.html` 后重启 `viewer` 容器。
3. 安全组 / 防火墙放行：TCP `1935`、`8888`、`8886`、`8889`，UDP `8189`（其余端口不要对公网开放，尤其 `9997` 管理 API 已限制为容器本机）。

> 推流认证账号为 `publisher`，密码定义在 `mediamtx.yml` 的 `authInternalUsers` 中（仓库里是占位值，部署前请改成自己的强密码）。修改密码后需要把新的 `mediamtx.yml` 重新上传到 compose 目录并重启 `mediamtx` 编排；`videocapture` 里填的推流地址（或环境变量 `VIDEOCAPTURE_LIVE_URL`）中的 `pass=` 也要同步修改。

## 3. 在 videocapture 里推流

1. 打开 `videocapture`，勾选「显示器采集」（或摄像头/视频文件）。
2. 右侧模式选择切换到「直播推流」。
3. 在「推流地址」里填自己的服务器地址（到 `/live` 为止，`?` 后是推流认证账号密码；也可以用环境变量 `VIDEOCAPTURE_LIVE_URL` 预设）：

   ```
   rtmp://服务器IP:1935/live?user=publisher&pass=你的推流密码
   ```

   不要填流名；每次开始直播时程序会自动生成 12 位随机密钥（形如 `ABCD-EFGH-JKLM`）并拼到路径末尾、`?` 之前，例如 `rtmp://.../live/ABCDEFGHJKLM?user=publisher&pass=...`。服务器只允许带正确账号密码的连接推流，陌生 IP 推流会被直接拒绝；观看端仍匿名只读，但必须知道随机密钥才能定位到具体流。
4. 点击开始按钮后弹出「直播密钥已生成」窗口，可复制密钥/观看信息；窗口里同时显示观看页地址与直接播放地址。密钥在本次直播期间也会显示在主界面推流地址下方。
5. 点击「开始倒计时」，3 秒倒计时结束后开始推流。
6. 推流参数（自动）：屏幕源会缩放为 1920×1080、30 FPS、H.264 High、CBR 1.8 Mbps（开启空间/时间自适应量化改善文字），音频 AAC 48 kHz 64 kbps，直播总码率约 1.9 Mbps（适配约 2.5～3 Mbps 公网出口带宽；本地录制不受影响，仍为屏幕原生分辨率 60 FPS）。推流过程中右上角会显示 `推流 1920 × 1080 · 30 FPS`。
7. 结束推流：点击悬浮控制条上的停止按钮；密钥随本次直播结束失效，下次开播会生成新的密钥。

## 4. 部署观看页 + 观众如何观看

### 4.1 部署观看页容器（只需一次）

观看页是一个带密钥输入框的网页（`viewer.html`），通过 `viewer-compose.yml` 用 nginx 容器提供，监听宿主机 **8886** 端口：

1. 在 1Panel「编排」→「创建编排」，「文件夹」填 `viewer`；
2. 把 `server/viewer-compose.yml` 的全部内容粘贴到编辑器（该文件已内嵌观看页，不需要另外上传 HTML）；
3. 点「确认」，列表出现 `viewer` 运行中即可；
4. 云安全组 / 1Panel 防火墙放行 TCP **8886**。

### 4.2 观众观看

观众用电脑或手机浏览器打开观看页：

```
http://服务器IP:8886/
```

在输入框输入主播提供的 12 位密钥（如 `ABCD-EFGH-JKLM`，输入时自动大写出带横线格式），点「观看直播」：

- 默认使用标准观看（HLS，延迟约 1～3 秒，兼容性最好）；
- 可切换到低延迟观看（WebRTC，延迟 < 1 秒）；如果一直转圈/连不上，通常是云服务器 NAT 1:1 映射，需要把公网 IP 告诉 WebRTC 服务端（`webrtcAdditionalHosts: ["服务器公网IP"]`）或直接切回标准观看；
- 不知道密钥的人打开观看页看到的是输入框，无法看到画面；服务端没有流列表，密钥为 12 位（约 60 bit 随机熵），无法枚举猜测。

`viewer.html` 默认根据浏览器地址栏的主机名拼出 `http://<主机>:8888/live/<密钥>/` 播放，所以服务器 IP 或域名变化时无需改页面。

<details>
<summary>不使用观看页时，也可以直接播放（需要知道完整密钥路径）</summary>

- HLS：`http://服务器IP:8888/live/<密钥>/`
- WebRTC：`http://服务器IP:8889/live/<密钥>/`
- 纯视频地址：`http://服务器IP:8888/live/<密钥>/index.m3u8`
- 嵌入网页：`<iframe src="http://服务器IP:8888/live/<密钥>/" style="width:100%;aspect-ratio:16/9;border:0" allowfullscreen></iframe>`

</details>

## 5. 公网使用注意事项

- **带宽**：直播单路约 1.9 Mbps（视频 1.8 Mbps + 音频 64 kbps）。实测云服务器从外网下载 HLS 分片约 2.5 Mbps，1 秒分片下载约 0.78 秒，仅够 1 路流畅观看；若要 2 人以上同时观看或更高码率，请升级云服务器公网带宽。
- **推流已启用账号密码认证**：`mediamtx.yml` 中 `authInternalUsers` 配置为观众匿名只读（`read`/`playback`）、仅 `publisher` 账号可推流（`publish`）。FFmpeg 的 RTMP 客户端不识别 `rtmp://user:pass@host` 形式，所以认证信息必须放在 URL 查询参数里：`rtmp://host:1935/live?user=publisher&pass=密码`；`videocapture` 会自动把随机密钥插到 `?` 之前。请勿把带 `pass=` 的推流地址发给观众，观众只需要 `http://服务器IP:8886/` 和本次随机密钥。

- **HTTPS**：局域网/公网 IP 直接访问 `http://IP:8888/...` 即可观看。如果已有域名并希望用 HTTPS，可用 Nginx/Caddy 反向代理本机 8888 端口（HLS）；WebRTC 通过 8889 端口和 UDP 8189 直连，用 HTTPS 时需同时配置 `webrtcAdditionalHosts` 与证书，详见 MediaMTX 官方文档。
- 推流端 `videocapture` 支持 `rtmp://`、`rtmps://`、`srt://`、`rtsp://`（服务器端对应协议需开启）。上面这套配置默认使用 RTMP。

## 6. 已验证情况

- 已用本机 RTMP 接收端对 `videocapture` 的直播模式做端到端验证：直播输出为 1920×1080、30 FPS、H.264 High、CBR 1.8 Mbps（总码率约 1.94 Mbps，2026-12-22 远程实测 1 秒分片 30 帧、分片约 243 KB、下载约 0.78 秒），音频为 AAC 48 kHz 立体声，停止推流后接收端正常收到流结束。早期 1080p60/10 Mbps 与实际 ~2.5 Mbps 服务器出口不匹配，会导致观看端持续缓冲。
- 本目录的 `mediamtx.yml` 按 MediaMTX v1.22.1 官方配置格式编写；不同大版本若有字段差异，启动日志会给出提示，按提示删除/调整未知字段即可。

## 7. 远程会议部署（8887 HTTPS + WebSocket 中继）

远程会议是在现有观看页目录 `viewer` 上增加两个服务：`vc-relay`（Node 中继，容器内部端口 8765，不直接对公网开放）和 nginx 的 HTTPS 会议站点（宿主机 **8887**）。直播观看页 `http://服务器IP:8886/` 保持不变。

> 为什么会议页必须用 HTTPS：浏览器只允许 HTTPS（或 localhost）页面使用麦克风和摄像头。会议页用自签证书提供 HTTPS，对方第一次打开时浏览器会提示“连接不是私密连接”，点“高级 → 继续前往 服务器IP（不安全）”即可，之后开麦/开摄像头正常。

### 7.1 更新文件（1Panel 文件管理）

进入 `/opt/1panel/docker/compose/viewer/`（如原目录名不同，以 1Panel「编排」里 `viewer` 的编排目录为准），把本目录（`server\`）下这些文件上传覆盖：

- `meeting.html`
- `meeting-relay.js`
- `default.conf`
- `viewer-compose.yml`（同时用于更新编排，见 7.2；原有 `index.html` 保留不动）

> 会议页 HTTPS 证书不随仓库提供。首次部署或服务器 IP 变化时，在 `viewer` 编排目录下执行下面的命令生成 `meeting-cert.pem` / `meeting-key.pem`（把 `你的服务器IP` 换成公网 IP）：

```bash
openssl req -x509 -newkey rsa:2048 -nodes -days 3650 \
  -keyout meeting-key.pem -out meeting-cert.pem \
  -subj "/CN=你的服务器IP" -addext "subjectAltName=IP:你的服务器IP"
```

### 7.2 更新编排并启动

1. 1Panel「编排」→ `viewer` →「编辑」，用本目录 `viewer-compose.yml` 的全部内容替换，点「确认」。首次启动会拉取 `node:20-alpine` 镜像，稍等片刻；
2. 列表里应出现 `vc-relay` 和 `vc-viewer` 两个容器均为运行中；`vc-viewer` 监听宿主机 `8886`（HTTP 观看页 + `/ws`）和 `8887`（HTTPS 会议页 + `/ws` + HLS 反向代理）。
3. 云安全组 / 1Panel 防火墙新增放行 TCP **8887**（其余端口不变）。
4. 服务器上用 `docker exec vc-viewer nginx -t` 可校验配置；`docker logs --tail 50 vc-relay` 可查看中继日志（如 `videocapture meeting relay listening on :8765`）。

> `default.conf` 通过 `host.docker.internal:8888`（compose 中 `extra_hosts: host.docker.internal:host-gateway`）把会议页的 `/live/` 请求反向代理到宿主机 MediaMTX 的 HLS 8888，因此不需要把 MediaMTX 加入同一 Docker 网络；若服务器 Docker 版本过旧不支持 `host-gateway`，请升级 Docker 或把 `default.conf` 中 `host.docker.internal` 改为服务器在 docker0 网桥的网关 IP（通常 `172.17.0.1`）。

### 7.3 发起会议

1. 软件模式选择「**远程会议**」，选择画面输入源；如需对方听到你说话，勾选「麦克风」和/或「桌面音频」；需要对方看到你本人时勾选「摄像头」（会合成到屏幕画面里）。
2. 点开始按钮，弹出会议密钥窗口：12 位密钥 + 加入链接 `https://服务器IP:8887/meeting.html`。点「复制加入信息」发给对方。
3. 主持人用浏览器打开链接、输入密钥、点「加入会议」：先看到主持人的屏幕/摄像头并听到主持人的声音；每个参会者都可以点「开麦」「开摄像头」。
4. 多方会议：浏览器参会者之间自动建立 WebRTC 点对点音视频（摄像头 640×360、语音直连），互相能看到、听到彼此；WebSocket 继续负责成员列表、聊天、主持人的多画面监看和低带宽兜底（WebRTC 连不上时仍能看到参会者缩略图、听到 16k 语音）。主持人会议窗口最多显示 6 位参会者画面。主持人自己的麦克风/摄像头由创建会议前的勾选决定：勾选麦克风后参会者才能听到主持人说话，勾选摄像头后参会者才能看到主持人画面（共享屏幕时以画中画显示）。
4. 结束会议：点会议窗口「结束会议」或关闭会议窗口；会议密钥立即失效。
5. 使用麦克风通话时，建议戴耳机，避免外放声音被麦克风再次采集形成回声；浏览器端已启用回声消除/降噪。
6. 带宽：主持人屏幕仍为 1080p30 约 1.8 Mbps；参会者之间的 WebRTC 音视频为点对点直连，不占服务器带宽；WebSocket 兜底仍为 16 kHz G.711 μ-law 语音与 256×144 JPEG 缩略图，供主持人端监看。
