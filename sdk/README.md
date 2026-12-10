# ZeroPlayer 播放扩展接口 v1

扩展作为独立进程运行。播放器负责打开媒体、解码、画面和播放时钟。剪辑面板可以自己保存入点、出点和工程，并使用播放器预览。接口首次随 0.2.0 提供。

### 开启与断开

在播放器画面上右键，勾选 **启用本机扩展接口**。默认关闭，仅本次前台会话生效。取消勾选、关闭窗口进入热驻留、退出程序，都会撤销接口。重新开启后客户端要重新连接。单个扩展可以随时释放自己的连接，其他客户端和当前播放继续工作。多个客户端共享同一个播放位置。

### 从 Python 连接

使用 Windows Python，在扩展环境安装 `pywin32`。从本目录运行 `python zeroplayer.py` 即可查看当前状态。在自己的模块中把 `zeroplayer.py` 放在导入路径内。

```python
from zeroplayer import Player

with Player() as player:
    state = player.state()
    if state["status"] == "ready":
        print(state["path"], state["position_seconds"])
        # 点击时间线中的标记时，用标记对应的媒体 ID 跳转。
        if not state["is_image"] and (state["duration_seconds"] or 0) > 3:
            accepted = player.seek(state["media_id"], 3.0)
```

在连接所在线程调用和释放客户端。自行创建的 Python 工作线程需在使用前 `pythoncom.CoInitialize()`，并在释放客户端后 `pythoncom.CoUninitialize()`。接口关闭时连接或调用会抛出 `pythoncom.com_error`。面板应结束这次连接，用户下次启用时再新建客户端。

### 原生调用约定

Windows COM Automation，CLSID 为 `{79875838-C719-4FEE-9383-7EA9164BA497}`。调用 `GetActiveObject`，查询 `IID_IDispatch`，使用 `DISPATCH_METHOD`。客户端与播放器放在同一交互桌面，以相同权限运行。启用后，该桌面能够连接的本机程序可读取当前文件路径、切换文件和控制播放。

| DISPID | 方法与参数（调用顺序） | 返回值 |
| --- | --- | --- |
| 1 | GetState() | BSTR，下面描述的 JSON 快照 |
| 2 | OpenMedia(path: BSTR) | BSTR，接受请求时返回新媒体 ID；路径无效或请求被拒绝时返回空串 |
| 3 | SetPaused(media_id: BSTR, paused: VT_BOOL) | VT_BOOL，播放器是否接受暂停状态变更 |
| 4 | Seek(media_id: BSTR, seconds: VT_R8) | VT_BOOL，播放器是否接受绝对时间定位 |
| 5 | StepFrame(media_id: BSTR, backward: VT_BOOL) | 0.4.0 起支持。VT_BOOL 表示逐帧请求已入队，backward 为真表示向后退一帧。Python 调用为 player.step_frame(media_id, backward=False)。 |

所有时间单位均为秒。媒体 ID 是字符串，每次打开都会更换。客户端应将标记与文件路径关联，执行控制时核对当前文件并使用当前连接获得的媒体 ID。已切换媒体、仍在加载或静态图模式下的播放控制返回 false。Seek 要求时间非负且有限；已知时长的媒体拒绝越界位置，不可拖动的媒体拒绝定位。返回 true 表示命令已接受，实际预览位置随解码更新。原生调用的参数按 IDispatch 约定逆序放入 DISPPARAMS。

快照包含 `api_version`、`status`、`media_id`、`path`、`is_image`、`paused`、`position_seconds`、`duration_seconds`。后三个字段在状态或数值尚不可用时为 JSON null。播放状态来自最近一次播放器事件。OpenMedia 接受已有媒体文件的绝对路径，沿用播放器支持的扩展名与选集行为。异步打开后，按返回 ID 查询快照；`ready` 可控制，`error` 表示打开失败，`loading` 表示等待，`empty` 表示当前无媒体。若 ID 已变化，应结束旧请求。外部面板只需在可见时查询。
