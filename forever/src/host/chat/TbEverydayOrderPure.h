#pragma once

#include <string>
#include <string_view>

namespace TortoiseBots::chatin
{
// Return an empty view for ordinary conversation. Only the complete line, without
// a terminal stop or exclamation mark, can be a movement order.
inline std::string_view EverydayOrder(std::string_view line, bool localize)
{
    if (!localize || line.empty())
        return {};
    while (!line.empty() && line.front() == ' ')
        line.remove_prefix(1);
    if (line.substr(0, 2) == "¡")
        line.remove_prefix(2);
    while (!line.empty())
    {
        if (line.back() == '!' || line.back() == '.' || line.back() == ' ' || line.back() == '\t')
            line.remove_suffix(1);
        else if (line.size() >= 3 && (line.substr(line.size() - 3) == "！" || line.substr(line.size() - 3) == "。"))
            line.remove_suffix(3);
        else
            break;
    }
    if (line.empty())
        return {};

    std::string lower(line);
    for (char& ch : lower)
        if (ch >= 'A' && ch <= 'Z')
            ch = char(ch - 'A' + 'a');

    struct Phrase { std::string_view words, command; };
    static constexpr Phrase phrases[] = {
        { "come here", "come" }, { "ко мне", "come" }, { "kommt her", "come" }, { "komm her", "come" },
        { "zu mir", "come" }, { "venez ici", "come" }, { "viens ici", "come" }, { "venez", "come" },
        { "venid aquí", "come" }, { "venid aqui", "come" }, { "vengan aquí", "come" }, { "vengan aqui", "come" },
        { "ven aquí", "come" }, { "ven aqui", "come" }, { "venid", "come" }, { "vengan", "come" },
        { "venham aqui", "come" }, { "vem aqui", "come" }, { "venham", "come" }, { "cola aqui", "come" },
        { "이리 와", "come" }, { "이리와", "come" }, { "여기로 와", "come" }, { "이리 와요", "come" }, { "过来", "come" },
        { "来这里", "come" }, { "到我这来", "come" }, { "過來", "come" }, { "來這裡", "come" }, { "到我這來", "come" },
        { "get off your mount", "dismount" }, { "спешиться", "dismount" }, { "absitzen", "dismount" },
        { "abmounten", "dismount" }, { "pied à terre", "dismount" }, { "descendez", "dismount" },
        { "desmontad", "dismount" }, { "desmonten", "dismount" }, { "desmontem", "dismount" },
        { "탈것 내려", "dismount" }, { "下坐骑", "dismount" }, { "下坐騎", "dismount" },
        { "follow me", "follow" }, { "come with me", "follow" }, { "with me", "follow" }, { "за мной", "follow" },
        { "folgt mir", "follow" }, { "folg mir", "follow" }, { "mir nach", "follow" },
        { "alle mir nach", "follow" }, { "kommt mit", "follow" }, { "komm mit", "follow" },
        { "suivez-moi", "follow" }, { "suivez moi", "follow" }, { "suis-moi", "follow" }, { "suis moi", "follow" },
        { "avec moi", "follow" }, { "seguidme", "follow" }, { "síganme", "follow" }, { "siganme", "follow" },
        { "sígueme", "follow" }, { "sigueme", "follow" }, { "conmigo", "follow" }, { "me sigam", "follow" },
        { "sigam-me", "follow" }, { "sigam me", "follow" }, { "me segue", "follow" }, { "comigo", "follow" },
        { "따라와", "follow" }, { "따라와요", "follow" }, { "따라오세요", "follow" }, { "나 따라와", "follow" },
        { "跟我来", "follow" }, { "跟着我", "follow" }, { "跟上", "follow" }, { "跟我走", "follow" }, { "跟我來", "follow" },
        { "跟著我", "follow" },
        { "mount up", "mount" }, { "get mounted", "mount" }, { "по коням", "mount" }, { "aufsitzen", "mount" },
        { "aufmounten", "mount" }, { "en selle", "mount" }, { "montez", "mount" }, { "a montar", "mount" },
        { "montad", "mount" }, { "monten", "mount" }, { "montem", "mount" }, { "탈것 타", "mount" },
        { "上坐骑", "mount" }, { "上坐騎", "mount" },
        { "wait", "stay" }, { "wait here", "stay" }, { "stay here", "stay" }, { "wait for me", "stay" },
        { "hold position", "stay" }, { "жди", "stay" }, { "стой", "stay" }, { "ждите", "stay" },
        { "стойте", "stay" }, { "wartet", "stay" }, { "wartet hier", "stay" }, { "warte hier", "stay" },
        { "bleibt hier", "stay" }, { "bleib hier", "stay" }, { "stehen bleiben", "stay" },
        { "position halten", "stay" }, { "attendez", "stay" }, { "attendez ici", "stay" },
        { "attends ici", "stay" }, { "restez ici", "stay" }, { "reste ici", "stay" }, { "bougez pas", "stay" },
        { "esperad", "stay" }, { "esperen", "stay" }, { "esperad aquí", "stay" }, { "esperad aqui", "stay" },
        { "esperen aquí", "stay" }, { "esperen aqui", "stay" }, { "espera aquí", "stay" },
        { "espera aqui", "stay" }, { "quedaos aquí", "stay" }, { "quédense aquí", "stay" },
        { "quedense aqui", "stay" }, { "esperem", "stay" }, { "esperem aqui", "stay" }, { "fiquem aqui", "stay" },
        { "fica aqui", "stay" }, { "espera aí", "stay" }, { "기다려", "stay" }, { "기다려요", "stay" },
        { "여기서 기다려", "stay" }, { "대기", "stay" }, { "멈춰", "stay" }, { "在这等", "stay" }, { "原地等待", "stay" },
        { "别动", "stay" }, { "待命", "stay" }, { "在這等", "stay" }, { "別動", "stay" }, { "原地待命", "stay" },
    };
    for (auto const& phrase : phrases)
        if (phrase.words == lower)
            return phrase.command;
    return {};
}
}
