#include "artcore/i18n.hpp"
#include "wardrobe.hpp"
#include <algorithm>
using art::tr;
namespace comic {
using art::Json;
static Garment describe(const Json& j) {
    Garment g;
    g.name = j.string("name", "Prenda");
    g.group = j.string("group", "");
    g.slot = j.string("slot", "");
    g.layer = j.number("layer", g.group == Wardrobe::kHair || g.group == Wardrobe::kBeard ? -1 : 50);
    return g;
}
Wardrobe::Wardrobe(const art::Library& lib) {
    for (const char* category : {"clothes", "accessories"})
        for (const std::string& ref : lib.list(category)) {
            Garment g;
            try { g = describe(lib.load(ref)); } catch (const std::exception&) { continue; }   // un archivo dañado no impide usar el resto
            g.ref = ref;
            byName_.emplace(g.name, all_.size());
            all_.push_back(std::move(g));
        }
}
std::vector<std::string> Wardrobe::groups() const {
    std::vector<std::string> out;
    for (const Garment& g : all_) if (!g.group.empty() && !isHair(g) && std::find(out.begin(), out.end(), g.group) == out.end()) out.push_back(g.group);
    std::sort(out.begin(), out.end());
    return out;
}
Garment Wardrobe::of(const Json& w) const {
    Garment g = describe(w);
    if (!g.group.empty()) return g;
    if (const auto i = byName_.find(g.name); i != byName_.end()) return all_[i->second];
    if (w.string("area", "") == "cabeza" && w.string("pattern", "") == "pelo") { g.group = g.name.rfind("Barba", 0) == 0 || g.name.rfind("Bigote", 0) == 0 ? kBeard : kHair; g.layer = -1; }
    return g;
}
std::string Wardrobe::put(art::Body& b, const Json& garment) const {
    const Garment g = of(garment);
    std::string gone;
    if (!g.slot.empty())
        for (size_t i = b.wear.size(); i-- > 0;)
            if (const Garment old = of(b.wear[i]); old.slot == g.slot) { gone = old.name; b.wear.erase(b.wear.begin() + long(i)); }
    size_t at = 0;
    for (size_t i = 0; i < b.wear.size(); ++i) if (of(b.wear[i]).layer <= g.layer) at = i + 1;
    b.wear.insert(b.wear.begin() + long(at), garment);
    return gone;
}
bool Wardrobe::stays(const Garment& g) { return isHair(g) || g.group == "Gafas y joyas" || g.group == "Piratas"; }
void Wardrobe::dress(art::Body& b, const std::vector<Json>& outfit) const {
    b.wear.erase(std::remove_if(b.wear.begin(), b.wear.end(), [&](const Json& w) { return !stays(of(w)); }), b.wear.end());
    for (const Json& w : outfit) put(b, w);
}
Json Wardrobe::outfit(const art::Body& b, const std::string& name) const {
    Json o = Json::object(), list = Json::array();
    for (const Json& w : b.wear) if (!stays(of(w)) && !w.boolean("off", false)) list.push(w);
    o.set("name", name);
    o.set("group", "Míos");
    o.set("wear", std::move(list));
    return o;
}
}  // namespace comic
