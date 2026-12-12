#pragma once

#include "runtime/BotNames.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <string>

namespace TortoiseBots::hire
{
using HireNameList = std::array<char const*, 12>;

struct HireNames
{
    HireNameList male, female, family;
};

inline HireNames const* LocalNames(uint8_t locale)
{
    // Indexed by the core's LocaleConstant. Slot 9 is LOCALE_none.
    static constexpr HireNames pools[] = {
        { { "Bramwell", "Hadrian", "Edric", "Corwin", "Rowan", "Garrick", "Orson", "Cedric", "Emrys", "Merrick", "Finnian", "Alden" },
          { "Brielle", "Cerys", "Tamsin", "Elowen", "Maeve", "Wren", "Hester", "Nell", "Ivy", "Sibyl", "Linnet", "Hazel" },
          { "Pineford", "Honeywell", "Ashfield", "Thornhill", "Saltwick", "Briarbank", "Frostwick", "Oathwood", "Rushmere", "Mossbrook", "Fairfen", "Wrenhill" } },
        { { "태윤", "현준", "성민", "시우", "도현", "승우", "지환", "하준", "재민", "준서", "윤호", "민호" },
          { "예린", "하린", "서윤", "수아", "은서", "서현", "채원", "지민", "다은", "지유", "나래", "유진" },
          { "은하수", "솔바람", "달그림자", "별가루", "산울림", "바닷길", "꽃구름", "새벽별", "봄이슬", "가을빛", "노을빛", "고요한숲" } },
        { { "Gaston", "Bastien", "Thierry", "Marcel", "Rémi", "Lucien", "Sylvain", "Armand", "Noël", "Hugo", "Yves", "Gaspard" },
          { "Aline", "Maëlle", "Solène", "Léonie", "Céleste", "Flore", "Odile", "Lise", "Colette", "Agathe", "Rosalie", "Mireille" },
          { "Boisclair", "Montrose", "Clairval", "Dumoulin", "Rivière", "Beaulieu", "Lacroix", "Duval", "Fontaine", "Chênevert", "Bellemare", "Rochefort" } },
        { { "Eckhart", "Wolfram", "Hartwig", "Gernot", "Rüdiger", "Volker", "Armin", "Wendel", "Thorben", "Falk", "Jost", "Dietmar" },
          { "Almut", "Lisbeth", "Mechthild", "Gisela", "Hedwig", "Ilse", "Jutta", "Marlene", "Edda", "Walburga", "Käthe", "Bärbel" },
          { "Kupferhain", "Weidenfels", "Silberfeld", "Schilfbach", "Auenfels", "Dornacker", "Wiesenhang", "Rabenau", "Windhorst", "Tannwald", "Birkenfurt", "Kieselgrund" } },
        { { "松涛", "云川", "远航", "江枫", "星河", "明轩", "清风", "浩宇", "文博", "长青", "天朗", "海峰" },
          { "晓月", "雨晴", "青荷", "若兰", "映雪", "秋霜", "春燕", "云霞", "紫萱", "明珠", "静怡", "雪莲" },
          { "青石桥", "松林谷", "白云山", "落叶城", "月光湖", "清泉湾", "银杏村", "南风港", "春雨巷", "枫林镇", "竹影峰", "星海岛" } },
        { { "書宇", "松岳", "柏翰", "承恩", "冠廷", "子安", "志遠", "俊傑", "家豪", "晨風", "致軒", "庭瑋" },
          { "雅婷", "欣怡", "詩涵", "靜雯", "心瑜", "芷晴", "雨柔", "若芸", "佩珊", "佳穎", "美琪", "怡君" },
          { "月桂灣", "青松嶺", "玉泉溪", "雲海村", "望海崖", "翠竹林", "山茶谷", "夜雨港", "金葉島", "星光湖", "龍泉鎮", "楓葉橋" } },
        { { "Íñigo", "Rodrigo", "Gonzalo", "Álvaro", "Diego", "Mateo", "Martín", "Félix", "Hernán", "Nuño", "Pelayo", "Jaime" },
          { "Jimena", "Leonor", "Aitana", "Nuria", "Rocío", "Lucía", "Inés", "Estela", "Alba", "Marina", "Elvira", "Clara" },
          { "Delgado", "Campos", "Robledo", "Castillo", "Montes", "Fuentes", "Rivera", "Castaño", "Olivares", "Cabrera", "Rosales", "Peñalba" } },
        { { "Emilio", "Julián", "Ángel", "Santiago", "Adrián", "Gael", "Joaquín", "Tomás", "Renato", "Nicolás", "Isaías", "Manuel" },
          { "Ximena", "Luz", "Itzel", "Citlali", "Yolanda", "Pilar", "Marisol", "Daniela", "Renata", "Paloma", "Sofía", "Natalia" },
          { "Carranza", "Serrano", "Espinoza", "Paredes", "Salcedo", "Lara", "Mendoza", "Trejo", "Vargas", "Nájera", "Santos", "Orozco" } },
        { { "Мирон", "Глеб", "Ярослав", "Вадим", "Фёдор", "Леонид", "Борис", "Никита", "Семён", "Роман", "Антон", "Олег" },
          { "Мирослава", "Вера", "Зоя", "Ирина", "Василиса", "Дарья", "Елена", "Надежда", "Ольга", "Лада", "Светлана", "Татьяна" },
          { "Сокол", "Север", "Мороз", "Рассвет", "Гром", "Янтарь", "Белогорье", "Лазурь", "Заря", "Клевер", "Ручей", "Иней" } },
        {},
        { { "João", "Caio", "Diogo", "Mateus", "Vinícius", "Rafael", "André", "Tiago", "Pedro", "Luís", "Davi", "Miguel" },
          { "Vitória", "Joana", "Bianca", "Marília", "Lívia", "Luana", "Rafaela", "Helena", "Beatriz", "Cecília", "Lorena", "Talita" },
          { "Oliveira", "Ferreira", "Ribeiro", "Almeida", "Carvalho", "Souza", "Moraes", "Costa", "Barbosa", "Pereira", "Machado", "Rocha" } },
        { { "Lorenzo", "Matteo", "Giulio", "Paolo", "Dario", "Bruno", "Marco", "Alessio", "Enzo", "Carlo", "Pietro", "Elio" },
          { "Viola", "Chiara", "Ginevra", "Giulia", "Lucia", "Franca", "Silvia", "Elisa", "Tiziana", "Fiorella", "Anna", "Bianca" },
          { "Moretti", "Lombardi", "Ricci", "Bianchi", "Ferrari", "Romano", "Fontana", "Marini", "Galli", "Greco", "Rossi", "Bellini" } }
    };
    return locale < std::size(pools) && locale != 9 ? &pools[locale] : nullptr;
}

template<class Accept>
std::string PickLocalName(HireNameList const& pool, uint32_t start, bool surname, Accept accept)
{
    for (std::size_t offset = 0; offset < pool.size(); ++offset)
    {
        std::string candidate = pool[(start + offset) % pool.size()];
        if (!IsUnfortunateBotName(candidate) && (!surname || !IsExcludedBotSurname(candidate)) && accept(candidate))
            return candidate;
    }
    return {};
}
}
