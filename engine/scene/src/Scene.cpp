#include <tramaxe/scene/Scene.hpp>
#include <algorithm>

namespace tramaxe {
EntityId Scene::create(const EntityDef& definition) {
    const EntityId id=nextId_++;
    entities_.push_back({id,definition});
    return id;
}
bool Scene::destroy(EntityId id) {
    const auto it=std::find_if(entities_.begin(),entities_.end(),[id](const Entity& e){return e.id==id;});
    if(it==entities_.end()) return false;
    entities_.erase(it);
    return true;
}
Entity* Scene::get(EntityId id) {
    const auto it=std::find_if(entities_.begin(),entities_.end(),[id](const Entity& e){return e.id==id;});
    return it==entities_.end()?nullptr:&*it;
}
const Entity* Scene::get(EntityId id) const {
    const auto it=std::find_if(entities_.begin(),entities_.end(),[id](const Entity& e){return e.id==id;});
    return it==entities_.end()?nullptr:&*it;
}
void Scene::clear(){entities_.clear();}
} // namespace tramaxe
