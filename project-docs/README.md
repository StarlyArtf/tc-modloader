# TC Mod Loader 项目文档站

直接打开 [站点首页](index.html) 查看项目概况、架构、变更及版本。安装、Mod 编写、SDK 和测试操作见[仓库文档索引](../docs/README.md)。

## 更新内容

- `data/project.json` 记录项目概况与技术栈。
- `data/architecture/current.json` 记录组件职责、运行时连接和发布流程。
- `data/releases.json` 记录版本日期、摘要和关联的变更 ID。`latest` 对应当前 `VERSION`。
- `data/changes/` 中每个 `YYYY-MM-DD-<slug>.json` 对应一项主要变更。以现有记录为例填写字段，用 Git 提交时间和 `seq` 排序。版本外的工作可用 `unreleased`，设计用 `draft` 状态。时间线采用北京时间。证据未经核实时使用 `not-verified:` 标记。

构建会重写页面的 `GEN` 区域。变更和版本详情页在首次构建时创建。修改已有条目的内容时，同步更新对应的详情页，保留其文件名及补充说明。

## 构建与校验

在仓库根目录运行以下命令。Windows PowerShell 5.1 使用 `powershell`，PowerShell 7 使用 `pwsh`。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File project-docs/tools/Build-ProjectDocs.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File project-docs/tools/Build-ProjectDocs.ps1 -ValidateOnly
```

完整构建生成索引和 HTML，组装并校验 `dist/project-docs/`。打开该目录的 `index.html` 可离线阅读，或将该目录作为静态站点部署。只读校验检查数据和现有页面的内部链接。
