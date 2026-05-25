# 基于 C++ Reactor 的高并发直播间后台服务系统

## 项目简介

这是一个面向 C++ 后台开发岗位的直播间后台服务项目，用于模拟直播平台的核心消息链路。项目基于 C++17 在 Linux 环境下实现简化版 Reactor 网络库，支持 TCP 长连接接入、直播间加入/退出、弹幕广播、心跳检测、异步日志、Redis 缓存统计、MySQL 弹幕持久化、限流保护、单元测试和压测客户端。

项目重点不是堆功能，而是围绕“长连接 + 直播间消息广播”这条主链路，逐步补齐网络、业务状态、缓存、持久化、稳定性和可验证性模块，便于简历展示和面试讲解。

## 技术栈

- C++17
- Linux / WSL
- Socket / TCP
- epoll + 非阻塞 IO
- Reactor 网络模型
- ThreadPool
- Redis / hiredis
- MySQL C API
- CMake
- GoogleTest
- 自研 benchmark_client

## 项目架构

```text
Client / benchmark_client / nc
        |
        v
TcpServer
  -> Socket / Channel / EpollPoller / EventLoop
        |
        v
TcpConnection
  -> 按 \n 拆分一行一个 JSON
        |
        v
ThreadPool
  -> JsonCodec
  -> DanmuService
        |
        +--> RoomManager     内存主状态，管理 fd / uid / room_id / 房间成员
        +--> TimerManager    小根堆心跳超时检测
        +--> RateLimiter     单用户弹幕限流
        +--> RedisClient     在线人数、用户集合、最近弹幕、热度排行
        +--> DanmuRepository MySQL 弹幕持久化
        +--> Logger          异步双缓冲日志
```

## 核心功能

- TCP 长连接接入。
- `join` / `quit` / `danmu` / `heartbeat` JSON 协议。
- 房间内弹幕广播，广播给同房间所有 TCP 连接。
- 内存态房间管理：连接、用户、房间成员关系。
- Redis 维护在线人数、房间用户集合、最近弹幕和热度排行榜。
- MySQL 异步持久化弹幕历史。
- 心跳检测和超时连接清理。
- 单用户弹幕限流：1 秒 3 条，10 秒 20 条。
- 单 IP 连接数限制：默认每 IP 最多 20 个连接。
- 异步双缓冲日志。
- 线程安全 ObjectPool 对象池。
- GoogleTest 单元测试。
- `benchmark_client` 压测客户端。

## 核心设计

### Reactor 网络模型

网络层由 `Socket`、`Channel`、`EpollPoller`、`EventLoop`、`TcpConnection`、`TcpServer` 组成，基于 epoll 和非阻塞 IO 实现简化版 Reactor。`TcpServer` 负责监听和连接管理，`TcpConnection` 负责单连接读写事件处理。

### IO 线程和业务线程池解耦

IO 线程只负责 epoll 事件、TCP 读写和按换行符拆分完整 JSON 消息。完整消息被投递到 `ThreadPool`，业务线程负责协议解析、房间状态更新、弹幕广播、Redis/MySQL 写入调度等工作，避免复杂业务阻塞 epoll IO 线程。

### RoomManager 内存主状态

`RoomManager` 是直播间实时广播的主状态，使用 `unordered_map` / `unordered_set` 保存 fd、uid、room_id 和房间成员关系。`Room` 只保存 fd 集合，不保存裸 `TcpConnection*`。连接对象通过 `weak_ptr` 查找，避免悬空指针和生命周期混乱。

### Redis 缓存/统计派生状态

Redis 只作为缓存和统计层，不作为广播连接列表来源。`join`、`quit`、`close`、`danmu` 等操作先修改内存主状态，再根据成功返回的状态快照更新 Redis。Redis 写失败只记录日志，不回滚内存状态，也不影响弹幕广播。

### MySQL 持久化

MySQL 用于可靠保存历史数据。当前阶段在弹幕成功广播后异步写入 `danmu_message` 表。MySQL 连接由 `MySQLConnectionPool` 管理，弹幕内容使用 `mysql_real_escape_string` 处理，写入失败只记录日志，不影响广播主流程。

### 小根堆定时器 + 懒删除

`TimerManager` 使用小根堆按过期时间管理连接心跳。每次刷新心跳时追加新节点，并用 `fd -> latest_expire_time` 记录最新过期时间。处理过期节点时，如果堆顶不是该 fd 最新时间，则说明是旧节点，直接跳过。这种懒删除策略避免频繁从堆中间删除元素。

### 异步双缓冲日志

业务线程调用 `LOG_INFO` / `LOG_WARN` / `LOG_ERROR` 时只写内存缓冲区，后台日志线程定期交换缓冲区并批量刷盘。这样减少业务线程同步写磁盘带来的阻塞和锁竞争。

### 限流策略

`RateLimiter` 使用 uid 维度滑动窗口限制弹幕频率。`IpConnectionLimiter` 使用 IP 维度计数限制单 IP 连接数。限流器内部只维护内存状态，不在持锁状态下执行 `send`、`close`、Redis 或 MySQL 操作。

### ObjectPool 设计

`ObjectPool<T>` 是线程安全的通用对象池，`acquire` 返回带自定义 deleter 的 `unique_ptr`，对象离开作用域自动归还。对象池使用共享状态避免池先析构后 deleter 访问悬空指针。当前没有强行接入 `TcpConnection`，因为连接对象由 `shared_ptr/weak_ptr`、fd、Channel、EventLoop 和回调共同管理，贸然池化容易引入旧状态污染和生命周期问题。

## 协议说明

协议采用“一行一个 JSON”，每条消息必须以 `\n` 结尾。

### join

```json
{"type":"join","uid":1001,"room_id":888}
```

成功响应：

```json
{"type":"join_ack","code":0,"room_id":888}
```

### quit

```json
{"type":"quit","uid":1001,"room_id":888}
```

成功响应：

```json
{"type":"quit_ack","code":0,"room_id":888}
```

### danmu

```json
{"type":"danmu","uid":1001,"room_id":888,"content":"主播666"}
```

当前 `content` 最大 512 字节，超过会返回错误，不会广播、写 Redis 或写 MySQL。

广播格式：

```json
{"type":"danmu","uid":1001,"room_id":888,"content":"主播666"}
```

### heartbeat

```json
{"type":"heartbeat","uid":1001}
```

成功响应：

```json
{"type":"heartbeat_ack","code":0}
```

### error

```json
{"type":"error","code":400,"message":"missing uid"}
```

限流错误：

```json
{"type":"error","code":429,"message":"too many danmu messages"}
```

心跳超时：

```json
{"type":"error","code":408,"message":"heartbeat timeout"}
```

## 目录结构

```text
.
├── CMakeLists.txt
├── README.md
├── examples
│   ├── echo_server.cpp
│   └── live_room_server.cpp
├── tools
│   └── benchmark_client.cpp
├── include/live_server
│   ├── base
│   │   ├── ObjectPool.h
│   │   ├── ThreadPool.h
│   │   └── TimerManager.h
│   ├── business
│   │   ├── DanmuService.h
│   │   ├── Room.h
│   │   ├── RoomManager.h
│   │   └── UserSession.h
│   ├── cache
│   │   ├── RedisClient.h
│   │   └── RedisConfig.h
│   ├── db
│   │   ├── MySQLConfig.h
│   │   ├── MySQLConnection.h
│   │   └── MySQLConnectionPool.h
│   ├── limit
│   │   ├── IpConnectionLimiter.h
│   │   └── RateLimiter.h
│   ├── log
│   │   ├── AsyncLogger.h
│   │   ├── LogBuffer.h
│   │   ├── Logger.h
│   │   └── LogLevel.h
│   ├── net
│   │   ├── Channel.h
│   │   ├── EpollPoller.h
│   │   ├── EventLoop.h
│   │   ├── InetAddress.h
│   │   ├── Socket.h
│   │   ├── TcpConnection.h
│   │   └── TcpServer.h
│   ├── protocol
│   │   └── JsonCodec.h
│   └── repository
│       └── DanmuRepository.h
├── sql
│   └── init.sql
├── src
│   ├── base
│   ├── business
│   ├── cache
│   ├── db
│   ├── limit
│   ├── log
│   ├── net
│   ├── protocol
│   └── repository
└── tests
    ├── test_ip_connection_limiter.cpp
    ├── test_json_codec.cpp
    ├── test_object_pool.cpp
    ├── test_rate_limiter.cpp
    ├── test_room_manager.cpp
    └── test_timer_manager.cpp
```

## 环境依赖

推荐使用 Linux 或 WSL。

```bash
sudo apt update
sudo apt install -y cmake redis-server libhiredis-dev mysql-server default-libmysqlclient-dev
```

单元测试可使用 FetchContent 自动拉取 GoogleTest；如果使用系统包，也可以安装：

```bash
sudo apt install -y libgtest-dev
```

说明：当前 `CMakeLists.txt` 会检测 `hiredis/hiredis.h`、`libhiredis`、`mysql/mysql.h` 和 `libmysqlclient`。如果缺少 Redis/MySQL 开发库，整个项目会配置失败，`echo_server` 也会受到影响。后续可增加 `ENABLE_REDIS` / `ENABLE_MYSQL` 开关，让 echo 示例在无 Redis/MySQL 环境下单独构建。

## 构建方式

```bash
cmake -S . -B build
cmake --build build -j
```

启用单元测试：

```bash
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## 启动方式

### 启动 Redis

```bash
redis-server
```

验证：

```bash
redis-cli PING
```

### 初始化 MySQL

```bash
mysql -uroot -p < sql/init.sql
```

默认 MySQL 配置在代码中为：

```text
host = 127.0.0.1
port = 3306
user = root
password = 123456
database = live_room
```

### echo_server

```bash
./build/echo_server 0.0.0.0 8080
```

测试：

```bash
nc 127.0.0.1 8080
hello
```

### live_room_server

```bash
./build/live_room_server 0.0.0.0 8080 4 127.0.0.1 6379
```

参数说明：

```text
argv[1] listen_ip，默认 0.0.0.0
argv[2] listen_port，默认 8080
argv[3] business_thread_num，默认 4
argv[4] redis_host，默认 127.0.0.1
argv[5] redis_port，默认 6379
```

### benchmark_client

```bash
./build/benchmark_client 127.0.0.1 8080 100 888 10 100
```

含义：100 个连接加入 888 房间，每个连接发送 10 条弹幕，每条弹幕间隔 100ms。

## Redis Key 设计

```text
String room:online:{room_id}  房间在线人数
Set    room:users:{room_id}   房间在线 uid 集合
List   room:danmu:{room_id}   最近弹幕，最多保留 100 条
ZSet   room:rank:hot          直播间热度排行榜
```

写入规则：

- `join` 新房间成功：`INCR room:online:{room_id}`、`SADD room:users:{room_id} uid`、`ZINCRBY room:rank:hot 1 room_id`。
- `join` 同一房间：只返回 ack，不重复增加在线人数。
- `join` 房间切换：对旧房间 `DECR/SREM`，对新房间 `INCR/SADD/ZINCRBY`。
- `quit` 或连接关闭：根据 `RoomManager` 返回的会话快照 `DECR/SREM`。
- `danmu` 广播成功：`LPUSH room:danmu:{room_id}`、`LTRIM 0 99`、`ZINCRBY room:rank:hot 1 room_id`。

## MySQL 表结构

初始化脚本位于 `sql/init.sql`。

- `user`：用户基础信息，字段包括 `id`、`nickname`、`create_time`。
- `room`：直播间基础信息，字段包括 `id`、`anchor_id`、`title`、`create_time`，并建立 `idx_anchor_id`。
- `danmu_message`：弹幕历史表，字段包括自增 `id`、`room_id`、`uid`、`content`、`create_time`，并建立 `idx_room_time(room_id, create_time)`。
- `gift_record`：礼物记录表，字段包括自增 `id`、`room_id`、`uid`、`gift_id`、`gift_count`、`create_time`，并建立 `idx_room_time(room_id, create_time)`。

查询最近弹幕：

```sql
SELECT room_id, uid, content, create_time
FROM danmu_message
ORDER BY id DESC
LIMIT 10;
```

## 测试说明

### nc 手动测试

终端 1：

```bash
nc 127.0.0.1 8080
{"type":"join","uid":1001,"room_id":888}
{"type":"heartbeat","uid":1001}
```

终端 2：

```bash
nc 127.0.0.1 8080
{"type":"join","uid":1002,"room_id":888}
{"type":"danmu","uid":1002,"room_id":888,"content":"主播666"}
```

两个客户端都应收到同一条弹幕广播。

Redis 验证：

```bash
redis-cli GET room:online:888
redis-cli SMEMBERS room:users:888
redis-cli LRANGE room:danmu:888 0 9
redis-cli ZREVRANGE room:rank:hot 0 9 WITHSCORES
```

MySQL 验证：

```bash
mysql -uroot -p live_room
SELECT room_id, uid, content, create_time FROM danmu_message ORDER BY id DESC LIMIT 10;
```

### gtest 单元测试

```bash
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

当前覆盖：

- `JsonCodec`：协议解析、缺字段、未知类型、非法 JSON。
- `RoomManager`：join、重复 join、房间切换、quit、removeConnection、空房间清理。
- `RateLimiter`：1 秒窗口、10 秒窗口、不同 uid 隔离、过期清理、并发安全。
- `IpConnectionLimiter`：连接拒绝、断开恢复、重复断开不减负、不同 IP 隔离、并发安全。
- `TimerManager`：未过期、到期返回、懒删除、weak_ptr 失效、多连接顺序。
- `ObjectPool`：获取、复用、reset、缓存上限、并发、池先析构安全。

Redis/MySQL 当前不连接真实服务做单元测试，属于后续集成测试范围。

## 压测说明

命令格式：

```bash
./build/benchmark_client <server_ip> <server_port> <connection_count> <room_id> <danmu_per_connection> <interval_ms>
```

小规模压测：

```bash
./build/benchmark_client 127.0.0.1 8080 100 888 10 100
```

中等规模压测：

```bash
./build/benchmark_client 127.0.0.1 8080 1000 888 10 50
```

输出指标：

```text
total_connections      计划连接数
success_connections    成功建立 TCP 连接数
failed_connections     连接失败数
total_send_messages    实际发送的 join/danmu/heartbeat/quit 消息数
total_recv_messages    收到的响应或广播消息数
error_responses        收到的 error JSON 次数
total_duration_ms      压测总耗时
qps                    total_send_messages / duration_seconds
avg_latency_ms         danmu 发送后收到任意响应的粗略平均延迟
latency_samples        延迟样本数
```

输出示例：

```text
========== benchmark report ==========
server: 127.0.0.1:8080
room_id: 888
total_connections: 100
success_connections: 100
failed_connections: 0
total_send_messages: 1300
total_recv_messages: 1280
error_responses: 0
total_duration_ms: 1234
qps: 1053.48
avg_latency_ms: 2.37
latency_samples: 1000
======================================
```

说明：上面只是输出格式示例，不代表本机实测性能数据。

## 项目亮点

- 自研简化版 Reactor 网络层，覆盖 Socket、Channel、Poller、EventLoop、TcpConnection、TcpServer。
- 使用业务线程池解耦 IO 和直播间业务处理，降低 epoll 线程阻塞风险。
- `RoomManager` 作为内存主状态管理房间成员，Redis 作为派生缓存统计，职责清晰。
- 使用小根堆定时器和懒删除策略实现心跳超时清理。
- 实现异步双缓冲日志，避免业务线程同步刷盘。
- 接入 Redis 和 MySQL，分别承担缓存统计和历史持久化职责。
- 实现弹幕限流和单 IP 连接数限制，提高异常流量下的稳定性。
- 提供 gtest 单元测试和 benchmark_client 压测客户端，方便验证核心模块正确性和基础吞吐表现。
- 实现线程安全 `ObjectPool<T>`，展示高频对象复用优化思路。

## 当前限制与后续优化

- 当前 benchmark_client 是“每连接一个线程 + 阻塞 socket”的简单版本，不适合极高连接数；后续可实现 epoll 压测器。
- 当前 ObjectPool 没有强行接入 `TcpConnection`，避免破坏 shared_ptr/weak_ptr 管理下的连接生命周期。
- Redis/MySQL 当前按单机部署设计，没有做分片、主从或集群。
- `live_reactor` 当前统一链接 Redis/MySQL 相关源文件，缺少依赖时 `echo_server` 也会配置失败；后续可增加可选构建开关。
- Redis/MySQL 目前没有 mock 接口和完整集成测试。
- 后续可以拆分网关服务、房间服务、消息服务，进一步贴近真实直播平台架构。
- 后续可以增加弹幕内容审核、风控策略和更完整的运维指标。
- 当前开发机器缺少 `cmake`，且 WSL 权限受限，因此部分功能需要在正常 Linux/WSL 环境中完成最终编译、单元测试和联调验证。
