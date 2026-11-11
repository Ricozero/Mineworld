# Mineworld

Mineworld 是一个使用 C++20 开发的多人在线体素游戏实验项目

## 已实现功能

- 本地游戏、远程游戏、无窗口客户端、专用服务器
- 基于 16×16×16 区块的体素世界、基础地形生成、多人同步
- 基于 EnTT 的玩家、机器人、物理实体
- 基于 bgfx、GLFW、ImGui 的渲染及界面
- 基于 Asio、UDP、KCP 的可靠、有序网络通信
- 基于 FlatBuffers 的协议序列化、反序列化
- Tracy 性能分析
- 资源管理器，支持热加载
- ImGui 纹理、动态字体贴图
- 方块纹理数组、Mipmap
- 聊天、调试命令、输入历史
- 选中方块、方块破坏、方块放置
- 生存、创造、旁观模式
- 世界时钟、昼夜系统

## 构建

项目使用 C++20、CMake、Ninja 和 vcpkg，并已在 MSVC 下测试通过

已加入 Windows / Linux 分支，Linux 分支尚未构建或运行验证

```console
cmake --build build --config Debug
```

可执行文件和运行配置生成到 `bin/`

修改头文件或类布局后，如果编译链接成功，但出现崩溃/输入无反应等疑难问题，尝时使用：

```console
cmake --build build --config Debug --clean-first
```

### 测试

测试统一由 `mineworld_tests` 目标构建，并使用 GoogleTest 注册独立用例，CTest 可以单独筛选用例并报告具体断言位置

```console
cmake -S . -B build -DMINEWORLD_BUILD_TESTS=ON
cmake --build build --config Debug
ctest --test-dir build --output-on-failure
```

## 运行

启动客户端：

```console
bin/mineworld.exe [client]
```

启动专用服务器：

```console
bin/mineworld.exe server
bin/mineworld.exe server --port 40001
```

启动无窗口客户端，默认直接连接服务器，也可以使用内置服务器：

```console
bin/mineworld.exe headless-client
bin/mineworld.exe headless-client --address 127.0.0.1 --port 40000
bin/mineworld.exe headless-client --integrated-server
bin/mineworld.exe headless-client --integrated-server --port 40001
```

## 计划

### 架构

- 事件系统
- 输入系统
- Lua，Sol2，协程
- 资源管理
  - 音乐，音效
  - 模型
  - 脚本
- 区域Region概念
  - 实体查询
  - 批量存取
  - 视锥测试
  - 玩法分区
- 服务器区块
  - 区块生成批量set接口
  - 增量修改
  - 热区块和冷区块，冷区块使用RLE+区间树/线段树或者LZ4
  - leveldb，使用LZ4
  - 固定大小的工作线程池
    - 主线程负责计算需求、更新状态机、投递任务和提交完成结果
    - 工作线程只读取 chunkPos、generationId 和不可变世界生成参数，生成 ChunkData 并写入线程安全完成队列
    - 提交前校验区块状态、requesterCount 和 generationId，过期结果直接丢弃
    - 服务器关闭时停止接收任务，清空未开始任务，等待工作线程退出并丢弃无效结果
- 客户端区块
  - 批量buildAirRows
  - 热缓存和冷缓存
  - 多线程网格构建
  - 贪婪网格，影响纹理/平滑光照/AO/透明
  - 远距离区块景深
  - 区块LOD，优化draw call
  - 区块边界用颜色表示不同加载状态
- 方块
  - 增加24旋转态，按照方向渲染
  - 定义数据化
  - 非方形方块
  - 几何LOD
- 实体
  - 方块实体
  - 敌人/中立/友好NPC
  - 增量同步
    - 每实体保存同步版本号；在收集同步状态时统一比较位置、速度、朝向、名称、类型和模式，变化才推进版本，避免散落的组件直接写入遗漏变化标志。
    - 每连接记录可见实体及最后成功发送的版本；首次进入视野或版本变化时发送实体状态。全局 bool 变化标志不能在第一个连接发送后清除，发送失败也不能推进连接记录。
    - 协议增加全量/增量标识和显式移除 ID 列表；实体离开视野或被销毁时发送移除，重新进入视野时发送完整状态。所有实体及可见集合均不变时不发送快照，连接保活继续使用现有消息。
    - 客户端按增量更新并保留未出现的实体；同时处理静止后恢复移动的插值时间，避免跨静止期间做长距离插值。验证多连接、发送失败、视野出入、销毁和模式切换。
- 代码结构
  - render_context.cpp拆分
  - game_client.cpp拆分
  - game_server.cpp拆分
  - main.cpp拆分

### 玩法

- 地形生成：Perlin Noise，Simplex Noise，3D Noise，Wave Function Collapse
- 世界生成：温度场/湿度场/大陆性/侵蚀度/山脉强度，河流，建筑
- 寻路算法：NavMesh，Jump Point Search
- 类似红石的门电路
- 传送
  - 重发coreChunks
  - 客户端视野，避免cull grid过大
  - lastChunkPos写成哨兵
- 多世界：World和WorldManager

### 网络

- 队头阻塞时考虑 KCP 多通道
- 字节令牌桶限制区块进入 KCP 的速率
- 考虑公网：三次握手，NAT
- 增加服务器错误，当前handleHandshake和onClientHello等地方出错会等待超时

### 渲染

- 线框模式
- 阴影映射
- 环境光遮蔽
- 方块光照传播算法
- 光线追踪

### 工具

- 多机器人压力测试
- 游戏内更改设置，客户端设置/世界设置
