#pragma once

// Answers while you type (every platform): a sum or a unit conversion typed in the address bar or in the start page
// search box is worked out on this computer. Nothing is fetched and no locale settings are used.
// answer() is the C++ version; script() is the start page's JavaScript twin quickAnswer(text) -- change both together.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>

namespace horeyeus::quick_answers {

struct Answer {
    std::string label;  // the whole row: "12 * 7 + 3 = 87"
    std::string value;  // the number alone: "87"
};

namespace detail {

inline constexpr size_t kMaxChars = 64;   // typed text, in characters
inline constexpr int kMaxDepth = 20;      // nested brackets
inline constexpr size_t kMaxHead = 40;    // characters before " = " that are shown whole

enum Kind { kLength, kWeight, kTemperature, kVolume, kSpeed, kTime, kData };

struct Unit {
    const char* symbol;  // shown in the label
    int kind;
    double num, den;     // in the base unit of the kind: (value + offset) * num / den
    double offset;
    bool cased;          // data symbols: the last letter (b = bit, B = byte) counts as typed
    const char* names;   // further spellings, lower case, separated by '|'
};

// The one table of both versions. Base units: m, g, degrees Celsius, ml, m/s, s, bit.
inline constexpr Unit kUnits[] = {
    {"mm", kLength, 1, 1000, 0, false, "millimeter|millimeters|millimetre|millimetres"},
    {"cm", kLength, 1, 100, 0, false, "centimeter|centimeters|centimetre|centimetres"},
    {"m", kLength, 1, 1, 0, false, "meter|meters|metre|metres"},
    {"km", kLength, 1000, 1, 0, false, "kilometer|kilometers|kilometre|kilometres"},
    {"in", kLength, 254, 10000, 0, false, "inch|inches"},
    {"ft", kLength, 3048, 10000, 0, false, "foot|feet"},
    {"yd", kLength, 9144, 10000, 0, false, "yard|yards|yds"},
    {"mi", kLength, 1609344, 1000, 0, false, "mile|miles"},
    {"nmi", kLength, 1852, 1, 0, false, "nautical mile|nautical miles"},
    {"mg", kWeight, 1, 1000, 0, false, "milligram|milligrams"},
    {"g", kWeight, 1, 1, 0, false, "gram|grams|gramme|grammes"},
    {"kg", kWeight, 1000, 1, 0, false, "kgs|kilo|kilos|kilogram|kilograms"},
    {"t", kWeight, 1000000, 1, 0, false, "tonne|tonnes"},
    {"oz", kWeight, 28349523125.0, 1000000000.0, 0, false, "ounce|ounces"},
    {"lb", kWeight, 45359237, 100000, 0, false, "lbs|pound|pounds"},
    {"st", kWeight, 635029318, 100000, 0, false, "stone|stones"},
    {"\xC2\xB0" "C", kTemperature, 1, 1, 0, false, "c|celsius|centigrade"},
    {"\xC2\xB0" "F", kTemperature, 5, 9, -32, false, "f|fahrenheit"},
    {"K", kTemperature, 1, 1, -273.15, false, "kelvin|kelvins"},
    {"mL", kVolume, 1, 1, 0, false, "milliliter|milliliters|millilitre|millilitres"},
    {"cL", kVolume, 10, 1, 0, false, "centiliter|centiliters|centilitre|centilitres"},
    {"dL", kVolume, 100, 1, 0, false, "deciliter|deciliters|decilitre|decilitres"},
    {"L", kVolume, 1000, 1, 0, false, "liter|liters|litre|litres"},
    {"m\xC2\xB3", kVolume, 1000000, 1, 0, false, "m3|cubic meter|cubic meters|cubic metre|cubic metres"},
    {"tsp", kVolume, 492892159375.0, 100000000000.0, 0, false, "teaspoon|teaspoons"},
    {"tbsp", kVolume, 1478676478125.0, 100000000000.0, 0, false, "tablespoon|tablespoons"},
    {"fl oz", kVolume, 295735295625.0, 10000000000.0, 0, false, "floz|fluid ounce|fluid ounces"},
    {"cup", kVolume, 2365882365.0, 10000000, 0, false, "cups"},
    {"pt", kVolume, 473176473, 1000000, 0, false, "pint|pints"},
    {"qt", kVolume, 946352946, 1000000, 0, false, "quart|quarts"},
    {"gal", kVolume, 3785411784.0, 1000000, 0, false, "gallon|gallons"},
    {"m/s", kSpeed, 1, 1, 0, false, ""},
    {"km/h", kSpeed, 5, 18, 0, false, "kmh|kph|kmph"},
    {"mph", kSpeed, 44704, 100000, 0, false, ""},
    {"kn", kSpeed, 1852, 3600, 0, false, "kt|kts|knot|knots"},
    {"ft/s", kSpeed, 3048, 10000, 0, false, "fps"},
    {"ms", kTime, 1, 1000, 0, false, "millisecond|milliseconds"},
    {"s", kTime, 1, 1, 0, false, "sec|secs|second|seconds"},
    {"min", kTime, 60, 1, 0, false, "mins|minute|minutes"},
    {"h", kTime, 3600, 1, 0, false, "hr|hrs|hour|hours"},
    {"d", kTime, 86400, 1, 0, false, "day|days"},
    {"wk", kTime, 604800, 1, 0, false, "week|weeks"},
    {"B", kData, 8, 1, 0, true, "byte|bytes"},
    {"KB", kData, 8000.0, 1, 0, true, "kilobyte|kilobytes"},
    {"MB", kData, 8000000.0, 1, 0, true, "megabyte|megabytes"},
    {"GB", kData, 8000000000.0, 1, 0, true, "gigabyte|gigabytes"},
    {"TB", kData, 8000000000000.0, 1, 0, true, "terabyte|terabytes"},
    {"PB", kData, 8000000000000000.0, 1, 0, true, "petabyte|petabytes"},
    {"KiB", kData, 8192.0, 1, 0, true, "kibibyte|kibibytes"},
    {"MiB", kData, 8388608.0, 1, 0, true, "mebibyte|mebibytes"},
    {"GiB", kData, 8589934592.0, 1, 0, true, "gibibyte|gibibytes"},
    {"TiB", kData, 8796093022208.0, 1, 0, true, "tebibyte|tebibytes"},
    {"b", kData, 1, 1, 0, true, "bit|bits"},
    {"Kb", kData, 1000.0, 1, 0, true, "kbit|kbits|kilobit|kilobits"},
    {"Mb", kData, 1000000.0, 1, 0, true, "mbit|mbits|megabit|megabits"},
    {"Gb", kData, 1000000000.0, 1, 0, true, "gbit|gbits|gigabit|gigabits"},
    {"Tb", kData, 1000000000000.0, 1, 0, true, "tbit|tbits|terabit|terabits"},
    {"Kib", kData, 1024.0, 1, 0, true, "kibit|kibits|kibibit|kibibits"},
    {"Mib", kData, 1048576.0, 1, 0, true, "mibit|mibits|mebibit|mebibits"},
    {"Gib", kData, 1073741824.0, 1, 0, true, "gibit|gibits|gibibit|gibibits"},
    {"Tib", kData, 1099511627776.0, 1, 0, true, "tibit|tibits|tebibit|tebibits"},
};

inline bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
inline bool is_digit(char c) { return c >= '0' && c <= '9'; }

inline std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

inline size_t char_count(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

// Trimmed, runs of white space made one space.
inline std::string clean(const std::string& typed) {
    std::string o;
    bool space = false;
    for (char c : typed) {
        if (is_space(c)) {
            space = !o.empty();
            continue;
        }
        if (space) {
            o += ' ';
            space = false;
        }
        o += c;
    }
    return o;
}

inline const Unit* find_unit(const std::string& typed) {
    const std::string low = lower(typed);
    for (const Unit& u : kUnits) {
        const std::string sym = u.symbol;
        if (u.cased) {
            if (typed.size() == sym.size() && typed.back() == sym.back() &&
                low.compare(0, low.size() - 1, lower(sym), 0, sym.size() - 1) == 0)
                return &u;
        } else if (low == lower(sym)) {
            return &u;
        }
        const std::string names = u.names;
        for (size_t at = 0; at < names.size();) {
            size_t end = names.find('|', at);
            if (end == std::string::npos) end = names.size();
            if (names.compare(at, end - at, low) == 0) return &u;
            at = end + 1;
        }
    }
    return nullptr;
}

// At most 10 significant digits, no trailing zeros, a point as the decimal sign.
inline std::string format(double v) {
    if (v == 0) return "0";
    // 25 digits tell a true tie from a near one; ties then go away from zero in both versions.
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::scientific << std::setprecision(24) << std::fabs(v);
    const std::string t = o.str();
    const size_t e_at = t.find('e');
    const std::string all = t.substr(0, 1) + t.substr(2, e_at - 2);
    int exp = std::stoi(t.substr(e_at + 1));
    std::string d = all.substr(0, 10);
    if (all[10] >= '5') {
        size_t k = d.size();
        while (k > 0 && d[k - 1] == '9') d[--k] = '0';
        if (k == 0) {
            d = "1";
            ++exp;
        } else {
            ++d[k - 1];
        }
    }
    while (d.size() > 1 && d.back() == '0') d.pop_back();
    const int n = static_cast<int>(d.size());
    std::string out = v < 0 ? "-" : "";
    if (exp >= 21 || exp < -6) {
        out += d.substr(0, 1);
        if (n > 1) out += "." + d.substr(1);
        out += (exp < 0 ? "e-" : "e+") + std::to_string(exp < 0 ? -exp : exp);
    } else if (exp < 0) {
        out += "0." + std::string(static_cast<size_t>(-exp - 1), '0') + d;
    } else if (exp + 1 >= n) {
        out += d + std::string(static_cast<size_t>(exp + 1 - n), '0');
    } else {
        out += d.substr(0, static_cast<size_t>(exp) + 1) + "." + d.substr(static_cast<size_t>(exp) + 1);
    }
    return out;
}

// The row's text: what comes before " = " never pushes the result out of the row.
inline std::string label(const std::string& head, const std::string& result) {
    if (char_count(head) <= kMaxHead) return head + " = " + result;
    size_t cut = 0, chars = 0;
    for (; cut < head.size(); ++cut) {
        if ((static_cast<unsigned char>(head[cut]) & 0xC0) != 0x80 && chars++ == kMaxHead - 1) break;
    }
    return head.substr(0, cut) + "\xE2\x80\xA6 = " + result;
}

// A small recursive descent parser over the cleaned text. Every step returns false when there is no answer.
struct Parser {
    const std::string& s;
    size_t i = 0;
    int depth = 0;
    int ops = 0;        // binary operators seen
    bool other = false;  // an operator other than '-' and '/'
    bool tight = false;  // a '-' or '/' without a space on both sides

    void skip() {
        while (i < s.size() && s[i] == ' ') ++i;
    }
    char peek() const { return i < s.size() ? s[i] : '\0'; }
    bool take(const char* token) {
        const size_t n = std::char_traits<char>::length(token);
        if (s.compare(i, n, token) != 0) return false;
        i += n;
        return true;
    }
    bool spaced() const { return i > 0 && s[i - 1] == ' ' && i + 1 < s.size() && s[i + 1] == ' '; }

    // Digits with a decimal point or a decimal comma, or thousands separated by two or more commas. A single comma
    // before three digits ("1,234") could be either, so it gives nothing: a wrong sum is worse than no answer.
    bool number(double& out) {
        const size_t at = i;
        while (i < s.size() && (is_digit(s[i]) || s[i] == '.' || s[i] == ',')) ++i;
        std::string run = s.substr(at, i - at);
        if (run.empty() || !is_digit(run.back())) return false;
        const size_t commas = static_cast<size_t>(std::count(run.begin(), run.end(), ','));
        const size_t points = static_cast<size_t>(std::count(run.begin(), run.end(), '.'));
        if (points > 1) return false;
        if (commas > 0) {
            if (points != 0) return false;
            const size_t first = run.find(',');
            const bool whole = first >= 1 && first <= 3 && run[0] != '0';  // could start a number with thousands
            if (commas == 1) {
                if (whole && run.size() - first == 4) return false;
                run[first] = '.';
            } else {
                if (!whole || (run.size() - first) % 4 != 0) return false;
                for (size_t k = first; k < run.size(); ++k)
                    if ((run[k] == ',') != ((k - first) % 4 == 0)) return false;
                run.erase(std::remove(run.begin(), run.end(), ','), run.end());
            }
        }
        std::istringstream in(run);
        in.imbue(std::locale::classic());
        return static_cast<bool>(in >> out) && std::isfinite(out);
    }

    // A number with an optional minus sign.
    bool signed_number(double& out) {
        skip();
        const bool negative = take("-");
        skip();
        if (!number(out)) return false;
        if (negative) out = -out;
        return true;
    }

    // Addition that leaves no rounding dust behind: 0.1 + 0.2 - 0.3 is 0.
    static double add(double a, double b) {
        const double r = a + b;
        return std::fabs(r) <= std::max(std::fabs(a), std::fabs(b)) * 1e-15 ? 0.0 : r;
    }

    bool expr(double& v) {
        if (!term(v)) return false;
        for (;;) {
            skip();
            const char c = peek();
            if (c != '+' && c != '-') return true;
            if (c == '+') other = true;
            else if (!spaced()) tight = true;
            ++i;
            ++ops;
            double r = 0;
            if (!term(r)) return false;
            v = add(v, c == '+' ? r : -r);
            if (!std::isfinite(v)) return false;
        }
    }
    bool term(double& v) {
        if (!unary(v)) return false;
        for (;;) {
            skip();
            const bool slash = peek() == '/';
            const bool slash_spaced = slash && spaced();
            bool divide = false;
            if (take("*") || take("x") || take("X") || take("\xC3\x97")) other = true;
            else if (take("/")) divide = true, tight = tight || !slash_spaced;
            else if (take("\xC3\xB7")) divide = true, other = true;
            else return true;
            ++ops;
            double r = 0;
            if (!unary(r) || (divide && r == 0)) return false;
            v = divide ? v / r : v * r;
            if (!std::isfinite(v)) return false;
        }
    }
    bool unary(double& v) {
        skip();
        if (!take("-")) return power(v);
        if (!unary(v)) return false;
        v = -v;
        return true;
    }
    bool power(double& v) {
        if (!atom(v)) return false;
        skip();
        if (!take("^")) return true;
        ++ops;
        other = true;
        double r = 0;
        if (!unary(r)) return false;  // powers go from the right
        v = std::pow(v, r);
        return std::isfinite(v);
    }
    bool atom(double& v) {
        skip();
        if (take("(")) {
            if (++depth > kMaxDepth || !expr(v)) return false;
            skip();
            if (!take(")")) return false;
            --depth;
            return true;
        }
        const size_t at = i;
        if (!number(v)) return false;
        // "0x10" is a code, not zero times ten.
        return !(i - at == 1 && s[at] == '0' && (peek() == 'x' || peek() == 'X'));
    }
};

// "15% of 80": the only use of "%".
inline std::optional<Answer> percent(const std::string& s) {
    Parser p{s};
    double a = 0, b = 0;
    if (!p.signed_number(a)) return std::nullopt;
    p.skip();
    if (!p.take("%")) return std::nullopt;
    p.skip();
    if (lower(s.substr(p.i, 2)) != "of") return std::nullopt;
    p.i += 2;
    if (!p.signed_number(b) || p.i != s.size()) return std::nullopt;
    const double r = a * b / 100;
    if (!std::isfinite(r)) return std::nullopt;
    const std::string value = format(r);
    return Answer{label(s, value), value};
}

// "5 km in miles", "5km to mi".
inline std::optional<Answer> conversion(const std::string& s) {
    Parser p{s};
    double a = 0;
    if (!p.signed_number(a)) return std::nullopt;
    p.skip();
    const std::string rest = s.substr(p.i), low = lower(rest);
    for (size_t at = 0; at + 4 <= low.size(); ++at) {
        const std::string word = low.substr(at, 4);
        if (word != " in " && word != " to ") continue;
        const Unit* from = find_unit(rest.substr(0, at));
        const Unit* to = find_unit(rest.substr(at + 4));
        if (!from || !to || from->kind != to->kind) continue;
        const double base = (a + from->offset) * from->num / from->den;
        const double r = base * to->den / to->num - to->offset;
        if (!std::isfinite(r)) return std::nullopt;
        const std::string value = format(r);
        return Answer{label(format(a) + " " + from->symbol, value + " " + to->symbol), value};
    }
    return std::nullopt;
}

// "12 * 7 + 3". `forced` (a leading "=") also takes "9/11".
inline std::optional<Answer> sum(const std::string& s, bool forced) {
    Parser p{s};
    double v = 0;
    if (!p.expr(v)) return std::nullopt;
    p.skip();
    if (p.i != s.size() || p.ops == 0) return std::nullopt;
    if (!forced && !p.other && p.tight) return std::nullopt;  // dates, phone numbers, "24/7"
    const std::string value = format(v);
    return Answer{label(s, value), value};
}

}  // namespace detail

// The answer to what is typed, or nothing when it is not a sum or a conversion.
inline std::optional<Answer> answer(const std::string& typed) {
    using namespace detail;
    if (typed.size() > kMaxChars * 4 || char_count(typed) > kMaxChars) return std::nullopt;
    std::string s = clean(typed);
    const bool forced = !s.empty() && s[0] == '=';
    if (forced) s = clean(s.substr(1));
    // Every answer holds a digit; most searches stop here.
    if (std::none_of(s.begin(), s.end(), is_digit)) return std::nullopt;
    if (auto a = percent(s)) return a;
    if (!forced)
        if (auto a = conversion(s)) return a;
    return sum(s, forced);
}

// The start page's twin of answer(): quickAnswer(text) gives {label,value} or null. The unit table is written from
// kUnits, so the factors cannot differ.
inline std::string script() {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(17) << "\nconst QA_UNITS=[";
    for (const detail::Unit& u : detail::kUnits) {
        o << "['" << u.symbol << "'," << u.kind << ',' << u.num << ',' << u.den << ',' << u.offset << ','
          << (u.cased ? 1 : 0) << ",'" << u.names << "'],";
    }
    o << "];" << R"QA(
function quickAnswer(text){
 if(typeof text!=='string'||[...text].length>64)return null;
 const clean=t=>t.replace(/[ \t\n\r\f\v]+/g,' ').replace(/^ | $/g,''),low=t=>t.replace(/[A-Z]/g,c=>c.toLowerCase());
 let s=clean(text);const forced=s[0]==='=';if(forced)s=clean(s.slice(1));
 if(!/[0-9]/.test(s))return null;
 let i=0,depth=0,ops=0,other=false,tight=false;
 const skip=()=>{while(s[i]===' ')i++;},fin=v=>Number.isFinite(v)?v:null,spaced=()=>s[i-1]===' '&&s[i+1]===' ';
 function num(){
  const at=i;while(i<s.length&&/[0-9.,]/.test(s[i]))i++;
  let r=s.slice(at,i);
  if(/^[1-9][0-9]{0,2}(,[0-9]{3}){2,}$/.test(r))r=r.replace(/,/g,'');
  else if(/^[1-9][0-9]{0,2},[0-9]{3}$/.test(r))return null;
  else if(/^[0-9]*,[0-9]+$/.test(r))r=r.replace(',','.');
  else if(!/^([0-9]*\.)?[0-9]+$/.test(r))return null;
  return fin(Number(r));
 }
 function signed(){skip();const neg=s[i]==='-';if(neg)i++;skip();const v=num();return v===null?null:neg?-v:v;}
 const add=(a,b)=>{const r=a+b;return Math.abs(r)<=Math.max(Math.abs(a),Math.abs(b))*1e-15?0:r;};
 function expr(){
  let v=term();
  while(v!==null){
   skip();const c=s[i];if(c!=='+'&&c!=='-')break;
   if(c==='+')other=true;else if(!spaced())tight=true;
   i++;ops++;const r=term();if(r===null)return null;v=fin(add(v,c==='+'?r:-r));
  }
  return v;
 }
 function term(){
  let v=unary();
  while(v!==null){
   skip();const c=s[i];
   const mul=c==='*'||c==='x'||c==='X'||c==='\u00d7',div=c==='/'||c==='\u00f7';
   if(!mul&&!div)break;
   if(c!=='/')other=true;else if(!spaced())tight=true;
   i++;ops++;const r=unary();if(r===null||(div&&r===0))return null;v=fin(div?v/r:v*r);
  }
  return v;
 }
 function unary(){skip();if(s[i]!=='-')return power();i++;const v=unary();return v===null?null:-v;}
 function power(){
  const a=atom();if(a===null)return null;
  skip();if(s[i]!=='^')return a;
  i++;ops++;other=true;const b=unary();return b===null?null:fin(Math.pow(a,b));
 }
 function atom(){
  skip();
  if(s[i]==='('){i++;if(++depth>20)return null;const v=expr();if(v===null)return null;skip();if(s[i]!==')')return null;i++;depth--;return v;}
  const at=i,v=num();
  if(v!==null&&s.slice(at,i)==='0'&&(s[i]==='x'||s[i]==='X'))return null;
  return v;
 }
 function format(v){
  if(v===0)return '0';
  const t=Math.abs(v).toExponential(24),p=t.indexOf('e'),all=t[0]+t.slice(2,p);
  let exp=parseInt(t.slice(p+1),10),d=all.slice(0,10).split('');
  if(all[10]>='5'){
   let k=d.length;while(k>0&&d[k-1]==='9')d[--k]='0';
   if(k===0){d=['1'];exp++;}else d[k-1]=String(Number(d[k-1])+1);
  }
  d=d.join('').replace(/0+$/,'');
  const n=d.length,sign=v<0?'-':'';
  if(exp>=21||exp<-6)return sign+d[0]+(n>1?'.'+d.slice(1):'')+(exp<0?'e-':'e+')+Math.abs(exp);
  if(exp<0)return sign+'0.'+'0'.repeat(-exp-1)+d;
  if(exp+1>=n)return sign+d+'0'.repeat(exp+1-n);
  return sign+d.slice(0,exp+1)+'.'+d.slice(exp+1);
 }
 function row(head,result,value){
  const h=[...head];
  return {label:(h.length>40?h.slice(0,39).join('')+'\u2026':head)+' = '+result,value:value};
 }
 function percent(){
  i=0;const a=signed();if(a===null)return null;
  skip();if(s[i]!=='%')return null;
  i++;skip();if(low(s.slice(i,i+2))!=='of')return null;
  i+=2;const b=signed();if(b===null||i!==s.length)return null;
  const r=fin(a*b/100);if(r===null)return null;
  const value=format(r);return row(s,value,value);
 }
 const unit=name=>QA_UNITS.find(u=>{
  const sym=u[0];
  if(u[5]?(name.length===sym.length&&name.slice(-1)===sym.slice(-1)&&low(name.slice(0,-1))===low(sym.slice(0,-1))):low(name)===low(sym))return true;
  return u[6]!==''&&u[6].split('|').indexOf(low(name))>=0;
 });
 function conversion(){
  i=0;const a=signed();if(a===null)return null;
  skip();const rest=s.slice(i),l=low(rest);
  for(let at=0;at+4<=l.length;at++){
   const word=l.slice(at,at+4);if(word!==' in '&&word!==' to ')continue;
   const from=unit(rest.slice(0,at)),to=unit(rest.slice(at+4));
   if(!from||!to||from[1]!==to[1])continue;
   const base=(a+from[4])*from[2]/from[3],r=fin(base*to[3]/to[2]-to[4]);
   if(r===null)return null;
   const value=format(r);return row(format(a)+' '+from[0],value+' '+to[0],value);
  }
  return null;
 }
 const found=percent()||(forced?null:conversion());
 if(found)return found;
 i=0;depth=0;ops=0;other=false;tight=false;
 const v=expr();if(v===null)return null;
 skip();
 if(i!==s.length||ops===0||(!forced&&!other&&tight))return null;
 const value=format(v);return row(s,value,value);
}
)QA";
    return o.str();
}

}  // namespace horeyeus::quick_answers
