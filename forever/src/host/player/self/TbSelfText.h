#pragma once

#include "../../TbTextPure.h"
#include "../../TbText.h"

namespace TortoiseBots::self::messages
{
// Same slot order as the module catalogue. The unused locale between ruRU and ptBR stays empty.
inline constexpr tbtext::TextRow Disabled{"self.Disabled", {
    "{1} is disabled on this server.",
    "이 서버에서는 {1} 기능을 사용할 수 없습니다.",
    "{1} est désactivé sur ce serveur.",
    "{1} ist auf diesem Server deaktiviert.",
    "此服务器已禁用 {1}。",
    "此伺服器已停用 {1}。",
    "{1} está desactivado en este servidor.",
    "{1} está desactivado en este servidor.",
    "На этом сервере команда {1} отключена.",
    nullptr,
    "{1} está desativado neste servidor.",
    "{1} è disattivato su questo server."
}};

inline constexpr tbtext::TextRow LazyUsage{"self.LazyUsage", {
    "Choose a role your class can play. {1}",
    "직업에 맞는 역할을 선택하세요. {1}",
    "Choisissez un rôle adapté à votre classe. {1}",
    "Wähle eine Rolle, die deine Klasse spielen kann. {1}",
    "请选择适合你职业的职责。{1}",
    "請選擇適合你職業的角色定位。{1}",
    "Elige un rol que tu clase pueda desempeñar. {1}",
    "Elige un rol que tu clase pueda desempeñar. {1}",
    "Выберите роль, доступную вашему классу. {1}",
    nullptr,
    "Escolha uma função disponível para sua classe. {1}",
    "Scegli un ruolo adatto alla tua classe. {1}"
}};

inline constexpr tbtext::TextRow Unknown{"self.Unknown", {
    "Unknown option. See {1} for the available switches.",
    "알 수 없는 설정입니다. {1} 명령어로 설정 목록을 확인하세요.",
    "Option inconnue. Utilisez {1} pour afficher les options.",
    "Unbekannte Option. Mit {1} siehst du alle Schalter.",
    "未知选项。输入 {1} 查看可用选项。",
    "未知選項。輸入 {1} 查看可用選項。",
    "Opción desconocida. Usa {1} para ver las opciones.",
    "Opción desconocida. Usa {1} para ver las opciones.",
    "Неизвестный параметр. Список доступен по команде {1}.",
    nullptr,
    "Opção desconhecida. Use {1} para ver as opções.",
    "Opzione sconosciuta. Usa {1} per vedere le opzioni."
}};

inline constexpr tbtext::TextRow Usage{"self.Usage", {
    "Usage: {1}",
    "사용법: {1}",
    "Utilisation : {1}",
    "Verwendung: {1}",
    "用法：{1}",
    "用法：{1}",
    "Uso: {1}",
    "Uso: {1}",
    "Использование: {1}",
    nullptr,
    "Uso: {1}",
    "Uso: {1}"
}};

inline constexpr tbtext::TextRow Unavailable{"self.Unavailable", {
    "Combat assistance is unavailable right now.",
    "지금은 전투 지원을 사용할 수 없습니다.",
    "L’assistance au combat est indisponible pour le moment.",
    "Die Kampfhilfe ist gerade nicht verfügbar.",
    "目前无法使用战斗辅助。",
    "目前無法使用戰鬥輔助。",
    "La asistencia de combate no está disponible ahora.",
    "La asistencia de combate no está disponible por ahora.",
    "Помощь в бою сейчас недоступна.",
    nullptr,
    "A assistência em combate não está disponível agora.",
    "L’assistenza in combattimento non è disponibile al momento."
}};

inline constexpr tbtext::TextRow Status{"self.Status", {
    "Combat assistance {1}, role {2}.",
    "전투 지원 {1}, 역할 {2}.",
    "Assistance au combat {1}, rôle {2}.",
    "Kampfhilfe {1}, Rolle {2}.",
    "战斗辅助{1}，职责：{2}。",
    "戰鬥輔助{1}，角色定位：{2}。",
    "Asistencia en combate {1}, rol {2}.",
    "Asistencia en combate {1}, rol {2}.",
    "Помощь в бою {1}, роль {2}.",
    nullptr,
    "Assistência em combate {1}, função {2}.",
    "Assistenza in combattimento {1}, ruolo {2}."
}};

inline constexpr tbtext::TextRow On{"self.On", {
    "on",
    "켜짐",
    "activée",
    "an",
    "已开启",
    "已開啟",
    "activada",
    "activada",
    "включена",
    nullptr,
    "ativada",
    "attiva"
}};

inline constexpr tbtext::TextRow Off{"self.Off", {
    "off",
    "꺼짐",
    "désactivée",
    "aus",
    "已关闭",
    "已關閉",
    "desactivada",
    "desactivada",
    "отключена",
    nullptr,
    "desativada",
    "disattiva"
}};

inline constexpr tbtext::TextRow NoRotation{"self.NoRotation", {
    "No rotation is available for your class.",
    "이 직업에 사용할 수 있는 기술 순서가 없습니다.",
    "Aucun cycle de sorts n’est disponible pour votre classe.",
    "Für deine Klasse gibt es keine Rotation.",
    "你的职业暂无可用的技能循环。",
    "你的職業目前沒有可用的技能循環。",
    "Tu clase no tiene una rotación disponible.",
    "Tu clase no tiene una rotación disponible.",
    "Для вашего класса нет доступной ротации.",
    nullptr,
    "Não há rotação disponível para sua classe.",
    "Non è disponibile una rotazione per la tua classe."
}};

inline constexpr tbtext::TextRow WarlockOnly{"self.WarlockOnly", {
    "This rotation is for warlocks only.",
    "이 기술 순서는 흑마법사 전용입니다.",
    "Ce cycle est réservé aux démonistes.",
    "Diese Rotation ist nur für Hexenmeister verfügbar.",
    "此技能循环仅限术士使用。",
    "此技能循環僅限術士使用。",
    "Esta rotación es solo para brujos.",
    "Esta rotación es solo para brujos.",
    "Эта ротация доступна только чернокнижникам.",
    nullptr,
    "Esta rotação é exclusiva de bruxos.",
    "Questa rotazione è riservata agli stregoni."
}};

inline constexpr tbtext::TextRow TooClose{"self.TooClose", {
    "Too close to shoot. Step back.",
    "너무 가까워서 쏠 수 없습니다. 뒤로 물러나세요.",
    "Cible trop proche pour tirer. Reculez.",
    "Du bist zu nah am Ziel. Geh zum Schießen einen Schritt zurück.",
    "目标太近，无法射击。请后退。",
    "目標太近，無法射擊。請後退。",
    "Estás demasiado cerca para disparar. Retrocede.",
    "Estás demasiado cerca para disparar. Aléjate.",
    "Цель слишком близко для выстрела. Отойдите назад.",
    nullptr,
    "Você está perto demais para atirar. Recue.",
    "Il bersaglio è troppo vicino per tirare. Fai un passo indietro."
}};

inline constexpr tbtext::TextRow OutOfRange{"self.OutOfRange", {
    "{1}: target out of range or out of sight.",
    "{1}: 대상이 사정거리 밖에 있거나 시야에 없습니다.",
    "{1} : cible hors de portée ou hors du champ de vision.",
    "{1} – Ziel außer Reichweite oder nicht in Sicht.",
    "{1}：目标超出距离或不在视野内。",
    "{1}：目標超出射程或不在視線內。",
    "{1}: objetivo fuera de alcance o de la línea de visión.",
    "{1}: objetivo fuera de alcance o de la línea de visión.",
    "{1} — цель слишком далеко или вне поля зрения.",
    nullptr,
    "{1}: alvo fora de alcance ou da linha de visão.",
    "{1}: bersaglio fuori portata o non in vista."
}};

inline constexpr tbtext::TextRow Resources{"self.Resources", {
    "Skipping {1}. Not enough mana or reagents.",
    "마나나 재료가 부족해 {1} 시전을 건너뜁니다.",
    "{1} ignoré par manque de mana ou de composants.",
    "{1} übersprungen. Es fehlen Mana oder Reagenzien.",
    "法力值或施法材料不足，跳过{1}。",
    "法力或施法材料不足，略過{1}。",
    "Se omite {1} por falta de maná o componentes.",
    "Se omite {1} por falta de maná o componentes.",
    "Пропускаем {1}. Не хватает маны или реагентов.",
    nullptr,
    "Ignorando {1} por falta de mana ou reagentes.",
    "{1} saltato per mancanza di mana o reagenti."
}};

inline std::string Reply(Player const* player, tbtext::TextRow const& row, std::vector<std::string> const& args = {})
{
    return tbtext::Fill(tbtext::Pick(row, tbtext::LocaleOf(player)), args);
}
}
