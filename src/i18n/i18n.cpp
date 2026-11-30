#include <unordered_map>
#include "i18n/i18n.h"

#include <memory>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "core/json.h"

namespace fsc::i18n {
namespace {

using Table = std::unordered_map<std::string, std::wstring>;

std::wstring wide_from_utf8(const std::string& text) {
  if (text.empty()) return {};
  const int needed =
      MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), needed);
  return out;
}

Table make_chinese() {
  Table table;
  // ---- application / windows -------------------------------------------
  table["app.title"] = L"FSC 终端";
  table["app.untitled"] = L"未命名";
  table["menu.file"] = L"文件(&F)";
  table["menu.file.new"] = L"新建连接(&N)…";
  table["menu.file.import"] = L"从 FinalShell 导入(&I)…";
  table["menu.file.settings"] = L"设置(&S)…";
  table["menu.file.exit"] = L"退出(&X)";
  table["menu.session"] = L"会话(&S)";
  table["menu.session.reconnect"] = L"重新连接(&R)";
  table["menu.session.duplicate"] = L"复制标签(&D)";
  table["menu.session.close"] = L"关闭标签(&C)";
  table["menu.session.close_all"] = L"关闭全部标签";
  table["menu.session.clear"] = L"清屏(&L)";
  table["menu.host"] = L"主机(&H)";
  table["menu.host.monitor"] = L"服务器监控(&M)";
  table["menu.host.files"] = L"文件管理(&F)";
  table["menu.host.commands"] = L"快捷命令(&Q)";
  table["menu.help"] = L"帮助(&H)";
  table["menu.help.about"] = L"关于(&A)…";
  table["menu.help.shortcuts"] = L"快捷键(&K)…";

  // ---- tree --------------------------------------------------------------
  table["tree.title"] = L"连接";
  table["tree.new"] = L"新建";
  table["tree.edit"] = L"编辑";
  table["tree.delete"] = L"删除";
  table["tree.connect"] = L"连接";
  table["tree.duplicate"] = L"复制";
  table["tree.sftp"] = L"打开 SFTP";
  table["tree.empty"] = L"暂无连接，右键新建或从 FinalShell 导入";

  // ---- connection dialog --------------------------------------------------
  table["conn.title.new"] = L"新建连接";
  table["conn.title.edit"] = L"编辑连接";
  table["conn.name"] = L"名称";
  table["conn.group"] = L"分组";
  table["conn.host"] = L"主机";
  table["conn.port"] = L"端口";
  table["conn.user"] = L"用户名";
  table["conn.auth"] = L"认证方式";
  table["conn.auth.password"] = L"密码";
  table["conn.auth.key"] = L"公钥";
  table["conn.auth.agent"] = L"SSH Agent";
  table["conn.password"] = L"密码";
  table["conn.password.ask"] = L"请输入登录密码";
  table["conn.password.remember"] = L"记住密码（加密保存）";
  table["conn.key.picked_switch"] = L"已选择私钥，认证方式已切换为公钥";
  table["conn.key_path"] = L"私钥文件";
  table["conn.key_passphrase"] = L"私钥口令";
  table["conn.proxy"] = L"代理";
  table["conn.proxy.none"] = L"不使用代理";
  table["conn.parent"] = L"跳板机";
  table["conn.parent.none"] = L"不使用跳板机";
  table["conn.encoding"] = L"编码";
  table["conn.terminal_type"] = L"终端类型";
  table["conn.description"] = L"备注";
  table["conn.browse"] = L"浏览…";
  table["conn.test"] = L"测试连接";
  table["conn.save"] = L"保存";
  table["conn.cancel"] = L"取消";
  table["conn.required"] = L"名称、主机、用户名不能为空";
  table["conn.testing"] = L"正在连接…";
  table["conn.test.ok"] = L"连接成功";
  table["conn.test.fail"] = L"连接失败";

  // ---- host key ----------------------------------------------------------
  table["hostkey.title"] = L"未知主机密钥";
  table["hostkey.body"] = L"主机的公钥指纹如下，确认无误后继续连接：";
  table["hostkey.changed"] = L"警告：主机密钥与上次记录不一致，可能存在中间人攻击！";
  table["hostkey.accept"] = L"接受并保存";
  table["hostkey.reject"] = L"取消";

  // ---- terminal ----------------------------------------------------------
  table["term.connecting"] = L"正在连接 %s …";
  table["term.connected"] = L"已连接 %s";
  table["term.closed"] = L"连接已关闭";
  table["term.error"] = L"连接错误：%s";
  table["term.copy"] = L"复制";
  table["term.paste"] = L"粘贴";
  table["term.select_all"] = L"全选";
  table["term.clear"] = L"清屏";
  table["term.reconnect"] = L"重新连接";

  // ---- file panel --------------------------------------------------------
  table["file.local"] = L"本地";
  table["file.remote"] = L"远程";
  table["file.upload"] = L"上传 →";
  table["file.download"] = L"← 下载";
  table["file.refresh"] = L"刷新";
  table["file.new_folder"] = L"新建目录";
  table["file.delete"] = L"删除";
  table["file.rename"] = L"重命名";
  table["file.parent"] = L"上级目录";
  table["file.name"] = L"名称";
  table["file.size"] = L"大小";
  table["file.mtime"] = L"修改时间";
  table["file.permissions"] = L"权限";
  table["file.transferring"] = L"正在传输 %s";
  table["file.done"] = L"完成";
  table["file.failed"] = L"失败：%s";
  table["file.confirm_delete"] = L"确定要删除 %s 吗？";
  table["file.this_pc"] = L"此电脑";
  table["file.path_hint"] = L"可直接输入路径，支持引号包裹";
  table["file.no_session"] = L"尚未连接，无法浏览远程目录";
  table["file.no_folder"] = L"未选择目录";

  // ---- monitor -----------------------------------------------------------
  table["monitor.cpu"] = L"CPU";
  table["monitor.memory"] = L"内存";
  table["monitor.swap"] = L"交换";
  table["monitor.disk"] = L"磁盘";
  table["monitor.network"] = L"网络";
  table["monitor.load"] = L"负载";
  table["monitor.uptime"] = L"运行时间";
  table["monitor.processes"] = L"进程数";
  table["monitor.unavailable"] = L"监控不可用";

  // ---- quick commands ----------------------------------------------------
  table["cmd.title"] = L"快捷命令";
  table["cmd.add"] = L"添加";
  table["cmd.remove"] = L"删除";
  table["cmd.send"] = L"发送";
  table["cmd.name"] = L"名称";
  table["cmd.command"] = L"命令";

  // ---- misc --------------------------------------------------------------
  table["common.ok"] = L"确定";
  // ---- ssh errors --------------------------------------------------------
  table["ssh.auth.failed"] = L"认证失败：用户名或密码不正确。";
  table["ssh.auth.pubkey_rejected"] = L"认证失败：服务器拒绝了这把私钥。";
  table["ssh.auth.method_unsupported"] = L"认证失败：服务器不支持所选的认证方式。";
  table["ssh.auth.timeout"] = L"认证失败：等待服务器响应超时。";
  table["ssh.auth.tried"] = L"已尝试：";
  table["ssh.auth.allowed"] = L"服务器允许：";
  table["ssh.auth.no_password"] = L"未填写密码";
  table["ssh.auth.by_key"] = L"私钥";
  table["ssh.auth.by_password"] = L"密码";
  table["ssh.auth.by_agent"] = L"SSH Agent";
  table["common.cancel"] = L"取消";
  table["common.yes"] = L"是";
  table["common.no"] = L"否";
  table["common.error"] = L"错误";
  table["common.warning"] = L"警告";
  table["common.info"] = L"提示";
  table["common.close"] = L"关闭";
  table["common.import"] = L"导入";
  table["settings.title"] = L"设置";
  table["settings.font"] = L"字体";
  table["settings.font_size"] = L"字号";
  table["settings.theme"] = L"主题";
  table["settings.theme.dark"] = L"深色";
  table["settings.theme.light"] = L"浅色";
  table["settings.language"] = L"语言";
  table["settings.language.hint"] = L"界面目前仅提供简体中文，可在 lang 目录放入翻译文件扩展";
  table["settings.download_dir"] = L"下载目录";
  table["settings.import.title"] = L"从 FinalShell 导入";
  table["settings.import.select"] = L"请选择 FinalShell 安装目录（包含 conn 与 config.json）";
  table["settings.import.result"] = L"导入 %d 个连接，跳过 %d 个";
  table["about.text"] = L"FSC 终端 " + wide_from_utf8(FSC_VERSION) +
                        L"\n自制 SSH 客户端，兼容 FinalShell 配置。\n"
                        L"界面基于 Win32，传输基于 libssh2，无第三方界面库。";
  table["shortcut.text"] =
      L"Ctrl+T 新建标签    Ctrl+W 关闭标签\n"
      L"Ctrl+Tab 切换标签\n"
      L"Ctrl+Shift+C / Ctrl+Shift+V 复制 / 粘贴\n"
      L"Ctrl+Shift+A 全选    右键 终端菜单\n"
      L"Ctrl+L 清屏    Ctrl+F 查找";
  return table;
}

Table g_custom;               // loaded from an external language file
Lang g_language = Lang::ZhCN;
const Table& chinese() {
  static const Table table = make_chinese();
  return table;
}

}  // namespace

const std::wstring& t(const std::string& key) {
  if (g_language == Lang::Custom && !g_custom.empty()) {
    auto it = g_custom.find(key);
    if (it != g_custom.end()) return it->second;
  }
  if (g_language == Lang::EnUS && !g_custom.empty()) {
    auto it = g_custom.find(key);
    if (it != g_custom.end()) return it->second;
  }
  const Table& table = chinese();
  auto it = table.find(key);
  if (it != table.end()) return it->second;
  static std::wstring fallback;
  fallback = wide_from_utf8(key);
  return fallback;
}

std::wstring tw(const std::string& key) { return t(key); }

bool load_table(const std::string& json_path, std::string* error) {
  Json root;
  const std::string text = read_text_file(json_path);
  if (text.empty()) {
    if (error) *error = "translation file is empty or missing: " + json_path;
    return false;
  }
  if (!Json::parse(text, root, error)) return false;
  if (!root.is_object()) {
    if (error) *error = "translation file must contain a JSON object";
    return false;
  }
  Table table;
  for (const auto& item : root.items()) {
    table[item.first] = wide_from_utf8(item.second.as_string());
  }
  g_custom = std::move(table);
  g_language = Lang::Custom;
  return true;
}

void set_language(Lang lang) { g_language = lang; }
Lang language() { return g_language; }

const wchar_t* language_name(Lang lang) {
  switch (lang) {
    case Lang::ZhCN: return L"简体中文";
    case Lang::EnUS: return L"English (external table)";
    case Lang::Custom: return L"自定义 (lang/*.json)";
  }
  return L"简体中文";
}

}  // namespace fsc::i18n
