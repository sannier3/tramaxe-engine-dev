#include <tramaxe/scene/Scene.hpp>
#include <utility>

namespace tramaxe {

EntityId Scene::create(const EntityDef& definition) {
    const EntityId id=nextId_++;
    index_.set(id,entities_.size());
    entities_.push_back({id,definition});
    return id;
}

bool Scene::destroy(EntityId id) {
    const auto position=index_.find(id);
    if(position==DenseIndex::npos) return false;
    if(position+1!=entities_.size()) {
        entities_[position]=std::move(entities_.back());
        index_.set(entities_[position].id,position);
    }
    entities_.pop_back();
    index_.erase(id);
    return true;
}

Entity* Scene::get(EntityId id) {
    const auto position=index_.find(id);
    return position==DenseIndex::npos?nullptr:&entities_[position];
}

const Entity* Scene::get(EntityId id) const {
    const auto position=index_.find(id);
    return position==DenseIndex::npos?nullptr:&entities_[position];
}

void Scene::clear() {
    entities_.clear();
    index_.clear();
}

} // namespace tramaxe
