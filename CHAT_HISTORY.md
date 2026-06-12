# Epoll Web Server 项目聊天记录汇总

> 本文档由 AI Agent 从 Cursor 对话记录中提取整理，方便你继续开发。

---

## 对话一：职业规划与项目推荐（2026-06-10）

### 用户需求
用户是一名嵌入式工程师，刚学完 Linux 高级编程，目标是找底薪 12000+ 的工作，希望推荐适合的项目写到简历中。

### 推荐项目

#### 项目一：工业物联网关（必做）
- **技术栈**：Modbus RTU/TCP + MQTT + 多线程 + SQLite + libmicrohttpd
- **周期**：3~4 周
- **市场价值**：工业 IoT 是国家战略方向，需求量大

#### 项目二：Epoll 高性能 Web 服务器（当前项目）
- **技术栈**：Linux C + Epoll ET + 线程池 + HTTP 协议
- **为什么有价值**：Epoll 是面试必问内容，体现高并发网络编程能力
- **简历写法**：基于 Epoll ET 模式实现高并发 Web 服务器，支持静态文件、JSON API 和文件上传

### 开发板推荐
- **首选**：正点原子 i.MX6ULL（资料最丰富，300~500 元）
- **备选**：STM32MP157（ST 原厂资料丰富）

### 最终项目规划
```
现在 → 板子到货前（约1-2周）
└── 项目A：Epoll Web 服务器（电脑上开发，零硬件依赖）

板子到货后（接下来3-4周）
└── 项目B：工业物联网关（移植到开发板）
```

---

## 对话二：Epoll Web Server 项目创建（2026-06-10）

### 开发环境
- VMware Ubuntu 22.04
- Windows VSCode + Remote - WSL（推荐组合）

### 项目目录结构
```
epoll-web-server/
├── Makefile
├── README.md
├── include/
│   ├── epoll_server.h      # Epoll 事件循环核心
│   ├── http_parser.h       # HTTP 协议解析器
│   ├── log.h               # 日志系统
│   ├── threadpool.h        # 线程池
│   └── util.h              # 工具函数
├── src/
│   ├── main.c              # 入口 + 信号处理
│   ├── epoll_server.c      # Epoll 事件循环核心
│   ├── http_parser.c       # HTTP 协议解析器
│   ├── threadpool.c        # 线程池实现
│   ├── log.c               # 日志系统
│   └── util.c              # 工具函数
└── www/
    └── index.html          # 演示页面
```

### 编译和运行
```bash
cd ~/epoll-web-server
make clean && make
./bin/server
```

### 测试命令
```bash
curl http://localhost:8080/
curl http://localhost:8080/api/status
curl http://localhost:8080/api/health
```

### 面试能讲的内容
- Epoll ET vs LT 的区别
- Reactor 模式
- 线程池避免频繁创建/销毁线程开销
- 非阻塞 I/O
- 惊群问题处理

---

## 对话三：Git 与 Gitee 操作（2026-06-10）

### Gitee 仓库地址
`https://gitee.com/salted-fish-has-a-little-dream/epoll-web-server`

### 完整操作流程

#### Windows 端 - 首次初始化并推送
```bash
cd D:\vscode\cursor_profile\apue_profile\epoll-web-server
git init
git add .
git commit -m "Initial commit: Epoll web server with thread pool"
git remote add origin https://gitee.com/salted-fish-has-a-little-dream/epoll-web-server.git
git branch -M main
git push -u origin main
```

#### Windows 端 - 以后更新代码
```bash
cd D:\vscode\cursor_profile\apue_profile\epoll-web-server
git add .
git commit -m "描述这次改了什么"
git push origin main
```

#### Ubuntu 端 - 克隆并编译
```bash
git clone https://gitee.com/salted-fish-has-a-little-dream/epoll-web-server.git
cd epoll-web-server
make clean && make
./bin/server
```

#### Ubuntu 端 - 更新代码
```bash
cd epoll-web-server
git pull origin main
make clean && make
```

---

## 对话四：编译问题修复（2026-06-10）

### 问题
编译报错：`http_parser.h` 中使用 `BUF_SIZE` 但未定义

### 原因
`BUF_SIZE` 定义在 `epoll_server.h`，但 `http_parser.h` 使用它时没有 include

### 修复
在 `include/http_parser.h` 开头添加：
```c
#include "epoll_server.h"
```

---

## 对话五：服务器运行问题（2026-06-10）

### 问题
执行 `./bin/server` 后没有输出，无法用 kill 杀掉进程

### 解答
- 服务器正常运行，没有输出是正常的（日志写入文件）
- Web 服务器会一直运行等待请求
- 用 `Ctrl+C` 停止，或另一个终端执行 `kill -9 $(lsof -ti:8080)`

### 验证服务器是否运行
```bash
cat log/server.log
curl http://localhost:8080/
```

---

## 下一步计划

### 短期（现在 - 开发板到货前）
- 完善 Epoll Web Server 功能
- 添加 CGI 支持
- 添加文件上传功能
- 性能优化

### 长期（开发板到货后）
- 工业物联网关项目
- Modbus 协议实现
- MQTT 云端通信
- SQLite 数据缓存
