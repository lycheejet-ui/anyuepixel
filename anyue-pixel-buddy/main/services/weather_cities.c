/*
 * 本地静态 48 城市 WGS-84 市政府/城区中心坐标目录
 *
 * 分组 A（珠三角九市，9 城）：广州、深圳、珠海、佛山、惠州、东莞、中山、江门、肇庆
 * 分组 B（全国主要城市及港澳，39 城）：北京、上海、天津、重庆、成都、杭州、南京、武汉、西安、
 *   苏州、郑州、长沙、合肥、济南、青岛、厦门、福州、南昌、南宁、昆明、贵阳、海口、三亚、沈阳、
 *   大连、长春、哈尔滨、石家庄、太原、兰州、西宁、乌鲁木齐、呼和浩特、拉萨、宁波、无锡、温州、
 *   香港、澳门
 */

#include "weather_cities.h"

#include <string.h>

static const weather_city_info_t k_city_catalog[] = {
    /* ---- Group A: 珠三角九市 (9) ---- */
    { "guangzhou", "广州", "广东", WEATHER_CITY_GROUP_PRD, 23.1291, 113.2644 },
    { "shenzhen",  "深圳", "广东", WEATHER_CITY_GROUP_PRD, 22.5431, 114.0579 },
    { "zhuhai",    "珠海", "广东", WEATHER_CITY_GROUP_PRD, 22.2710, 113.5767 },
    { "foshan",    "佛山", "广东", WEATHER_CITY_GROUP_PRD, 23.0215, 113.1214 },
    { "huizhou",   "惠州", "广东", WEATHER_CITY_GROUP_PRD, 23.1115, 114.4158 },
    { "dongguan",  "东莞", "广东", WEATHER_CITY_GROUP_PRD, 23.0207, 113.7518 },
    { "zhongshan", "中山", "广东", WEATHER_CITY_GROUP_PRD, 22.5176, 113.3928 },
    { "jiangmen",  "江门", "广东", WEATHER_CITY_GROUP_PRD, 22.5787, 113.0819 },
    { "zhaoqing",  "肇庆", "广东", WEATHER_CITY_GROUP_PRD, 23.0472, 112.4651 },

    /* ---- Group B: 全国主要城市 (37 必选 + 香港 + 澳门 = 39) ---- */
    { "beijing",    "北京",     "直辖市", WEATHER_CITY_GROUP_MAJOR, 39.9042, 116.4074 },
    { "shanghai",   "上海",     "直辖市", WEATHER_CITY_GROUP_MAJOR, 31.2304, 121.4737 },
    { "tianjin",    "天津",     "直辖市", WEATHER_CITY_GROUP_MAJOR, 39.0842, 117.2010 },
    { "chongqing",  "重庆",     "直辖市", WEATHER_CITY_GROUP_MAJOR, 29.5630, 106.5516 },
    { "chengdu",    "成都",     "四川",   WEATHER_CITY_GROUP_MAJOR, 30.5728, 104.0668 },
    { "hangzhou",   "杭州",     "浙江",   WEATHER_CITY_GROUP_MAJOR, 30.2741, 120.1551 },
    { "nanjing",    "南京",     "江苏",   WEATHER_CITY_GROUP_MAJOR, 32.0603, 118.7969 },
    { "wuhan",      "武汉",     "湖北",   WEATHER_CITY_GROUP_MAJOR, 30.5928, 114.3055 },
    { "xian",       "西安",     "陕西",   WEATHER_CITY_GROUP_MAJOR, 34.3416, 108.9398 },
    { "suzhou",     "苏州",     "江苏",   WEATHER_CITY_GROUP_MAJOR, 31.2990, 120.5853 },
    { "zhengzhou",  "郑州",     "河南",   WEATHER_CITY_GROUP_MAJOR, 34.7466, 113.6254 },
    { "changsha",   "长沙",     "湖南",   WEATHER_CITY_GROUP_MAJOR, 28.2282, 112.9388 },
    { "hefei",      "合肥",     "安徽",   WEATHER_CITY_GROUP_MAJOR, 31.8206, 117.2272 },
    { "jinan",      "济南",     "山东",   WEATHER_CITY_GROUP_MAJOR, 36.6512, 117.1201 },
    { "qingdao",    "青岛",     "山东",   WEATHER_CITY_GROUP_MAJOR, 36.0671, 120.3826 },
    { "xiamen",     "厦门",     "福建",   WEATHER_CITY_GROUP_MAJOR, 24.4798, 118.0894 },
    { "fuzhou",     "福州",     "福建",   WEATHER_CITY_GROUP_MAJOR, 26.0745, 119.2965 },
    { "nanchang",   "南昌",     "江西",   WEATHER_CITY_GROUP_MAJOR, 28.6820, 115.8579 },
    { "nanning",    "南宁",     "广西",   WEATHER_CITY_GROUP_MAJOR, 22.8170, 108.3665 },
    { "kunming",    "昆明",     "云南",   WEATHER_CITY_GROUP_MAJOR, 24.8801, 102.8329 },
    { "guiyang",    "贵阳",     "贵州",   WEATHER_CITY_GROUP_MAJOR, 26.6470, 106.6302 },
    { "haikou",     "海口",     "海南",   WEATHER_CITY_GROUP_MAJOR, 20.0440, 110.1999 },
    { "sanya",      "三亚",     "海南",   WEATHER_CITY_GROUP_MAJOR, 18.2528, 109.5120 },
    { "shenyang",   "沈阳",     "辽宁",   WEATHER_CITY_GROUP_MAJOR, 41.8057, 123.4315 },
    { "dalian",     "大连",     "辽宁",   WEATHER_CITY_GROUP_MAJOR, 38.9140, 121.6147 },
    { "changchun",  "长春",     "吉林",   WEATHER_CITY_GROUP_MAJOR, 43.8171, 125.3235 },
    { "harbin",     "哈尔滨",   "黑龙江", WEATHER_CITY_GROUP_MAJOR, 45.8038, 126.5350 },
    { "shijiazhuang","石家庄",  "河北",   WEATHER_CITY_GROUP_MAJOR, 38.0428, 114.5149 },
    { "taiyuan",    "太原",     "山西",   WEATHER_CITY_GROUP_MAJOR, 37.8706, 112.5489 },
    { "lanzhou",    "兰州",     "甘肃",   WEATHER_CITY_GROUP_MAJOR, 36.0611, 103.8343 },
    { "xining",     "西宁",     "青海",   WEATHER_CITY_GROUP_MAJOR, 36.6171, 101.7782 },
    { "urumqi",     "乌鲁木齐", "新疆",   WEATHER_CITY_GROUP_MAJOR, 43.8256,  87.6168 },
    { "hohhot",     "呼和浩特", "内蒙古", WEATHER_CITY_GROUP_MAJOR, 40.8426, 111.7492 },
    { "lhasa",      "拉萨",     "西藏",   WEATHER_CITY_GROUP_MAJOR, 29.6500,  91.1000 },
    { "ningbo",     "宁波",     "浙江",   WEATHER_CITY_GROUP_MAJOR, 29.8683, 121.5440 },
    { "wuxi",       "无锡",     "江苏",   WEATHER_CITY_GROUP_MAJOR, 31.4912, 120.3119 },
    { "wenzhou",    "温州",     "浙江",   WEATHER_CITY_GROUP_MAJOR, 27.9938, 120.6994 },
    { "hongkong",   "香港",     "特别行政区", WEATHER_CITY_GROUP_MAJOR, 22.3193, 114.1694 },
    { "macau",      "澳门",     "特别行政区", WEATHER_CITY_GROUP_MAJOR, 22.1987, 113.5439 },
};

size_t weather_city_count(void)
{
    return sizeof(k_city_catalog) / sizeof(k_city_catalog[0]);
}

const weather_city_info_t *weather_city_at(size_t index)
{
    if (index >= weather_city_count()) {
        return NULL;
    }
    return &k_city_catalog[index];
}

const weather_city_info_t *weather_city_find_by_id(const char *city_id)
{
    if (city_id == NULL || city_id[0] == '\0') {
        return NULL;
    }
    size_t n = weather_city_count();
    for (size_t i = 0U; i < n; i++) {
        if (strcmp(k_city_catalog[i].id, city_id) == 0) {
            return &k_city_catalog[i];
        }
    }
    return NULL;
}

const weather_city_info_t *weather_city_default(void)
{
    return &k_city_catalog[0];
}

bool weather_city_is_in_catalog(const char *city_id)
{
    return weather_city_find_by_id(city_id) != NULL;
}
