#include <tramaxe/physics/Physics.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace tramaxe {
namespace {
struct Contact { Vec3 normal{}; float penetration = 0.0f; bool touching = false; };

Contact spheres(const RigidBody& a, const RigidBody& b) {
    const Vec3 delta=b.position-a.position;
    const float r=a.definition.radius+b.definition.radius;
    const float distSquared=dot(delta,delta);
    if(distSquared>=r*r) return {};
    const float dist=std::sqrt(distSquared);
    return {dist>1e-6f?delta/dist:Vec3{1,0,0},r-dist,true};
}
Contact boxes(const RigidBody& a,const RigidBody& b) {
    const Vec3 d=b.position-a.position;
    const Vec3 overlap=a.definition.halfExtents+b.definition.halfExtents-Vec3{std::abs(d.x),std::abs(d.y),std::abs(d.z)};
    if(overlap.x<=0 || overlap.y<=0 || overlap.z<=0) return {};
    if(overlap.x<=overlap.y && overlap.x<=overlap.z) return {{d.x>=0?1.0f:-1.0f,0,0},overlap.x,true};
    if(overlap.y<=overlap.z) return {{0,d.y>=0?1.0f:-1.0f,0},overlap.y,true};
    return {{0,0,d.z>=0?1.0f:-1.0f},overlap.z,true};
}
Contact sphereToBox(const RigidBody& sphere,const RigidBody& box) {
    const Vec3 ext=box.definition.halfExtents;
    const Vec3 local=sphere.position-box.position;
    const Vec3 closest=box.position+clamp(local,-ext,ext);
    const Vec3 delta=closest-sphere.position; // points from sphere to box
    const float d2=dot(delta,delta);
    const float r=sphere.definition.radius;
    if(d2>=r*r) return {};
    if(d2>1e-10f) {
        const float d=std::sqrt(d2);
        return {delta/d,r-d,true};
    }
    // Sphere center is within the box; choose nearest outward face.
    const Vec3 clearance=ext-Vec3{std::abs(local.x),std::abs(local.y),std::abs(local.z)};
    Vec3 outward{};
    float best=clearance.x;
    outward={local.x>=0?1.0f:-1.0f,0,0};
    if(clearance.y<best){ best=clearance.y; outward={0,local.y>=0?1.0f:-1.0f,0}; }
    if(clearance.z<best){ best=clearance.z; outward={0,0,local.z>=0?1.0f:-1.0f}; }
    return {-outward,r+best,true};
}
Contact detect(const RigidBody& a,const RigidBody& b) {
    if(a.definition.shape==ColliderShape::Sphere && b.definition.shape==ColliderShape::Sphere) return spheres(a,b);
    if(a.definition.shape==ColliderShape::Box && b.definition.shape==ColliderShape::Box) return boxes(a,b);
    if(a.definition.shape==ColliderShape::Sphere) return sphereToBox(a,b);
    Contact c=sphereToBox(b,a);
    c.normal=-c.normal;
    return c;
}
void resolve(RigidBody& a,RigidBody& b,const Contact& c) {
    const float invSum=a.inverseMass+b.inverseMass;
    if(invSum<=0.0f) return;
    const Vec3 relative=b.velocity-a.velocity;
    const float normalVelocity=dot(relative,c.normal);
    float impulseMagnitude=0.0f;
    if(normalVelocity<0.0f) {
        const float restitution=std::min(a.definition.restitution,b.definition.restitution);
        impulseMagnitude=-(1.0f+restitution)*normalVelocity/invSum;
        const Vec3 impulse=c.normal*impulseMagnitude;
        a.velocity-=impulse*a.inverseMass;
        b.velocity+=impulse*b.inverseMass;
    }
    const Vec3 rv=b.velocity-a.velocity;
    const Vec3 tangentVector=rv-c.normal*dot(rv,c.normal);
    const float tangentLength=length(tangentVector);
    if(tangentLength>1e-5f && impulseMagnitude>0.0f) {
        const Vec3 tangent=tangentVector/tangentLength;
        float tangentImpulse=-dot(rv,tangent)/invSum;
        const float mu=std::sqrt(a.definition.friction*b.definition.friction);
        tangentImpulse=std::clamp(tangentImpulse,-impulseMagnitude*mu,impulseMagnitude*mu);
        a.velocity-=tangent*(tangentImpulse*a.inverseMass);
        b.velocity+=tangent*(tangentImpulse*b.inverseMass);
    }
    constexpr float slop=0.0007f;
    constexpr float bias=0.75f;
    const float correction=std::max(0.0f,c.penetration-slop)*bias/invSum;
    a.position-=c.normal*(correction*a.inverseMass);
    b.position+=c.normal*(correction*b.inverseMass);
}
}
BodyId PhysicsWorld::createBody(const BodyDef& definition) {
    RigidBody body{};
    body.id=nextId_++;
    body.definition=definition;
    body.definition.radius=std::max(0.001f,definition.radius);
    body.definition.halfExtents=clamp(definition.halfExtents,{0.001f,0.001f,0.001f},{1e5f,1e5f,1e5f});
    body.definition.friction=std::clamp(definition.friction,0.0f,1.0f);
    body.definition.restitution=std::clamp(definition.restitution,0.0f,1.0f);
    body.definition.linearDamping=std::max(0.0f,definition.linearDamping);
    body.position=definition.position;
    body.inverseMass=definition.mass>0.0f ? 1.0f/definition.mass : 0.0f;
    index_.set(body.id,bodies_.size());
    bodies_.push_back(body);
    return body.id;
}
bool PhysicsWorld::destroyBody(BodyId id) {
    const auto position=index_.find(id);
    if(position==DenseIndex::npos) return false;
    if(position+1!=bodies_.size()) {
        bodies_[position]=bodies_.back();
        index_.set(bodies_[position].id,position);
    }
    bodies_.pop_back();
    index_.erase(id);
    return true;
}
RigidBody* PhysicsWorld::get(BodyId id) {
    const auto position=index_.find(id);
    return position==DenseIndex::npos?nullptr:&bodies_[position];
}
const RigidBody* PhysicsWorld::get(BodyId id) const {
    const auto position=index_.find(id);
    return position==DenseIndex::npos?nullptr:&bodies_[position];
}
void PhysicsWorld::addForce(BodyId id, Vec3 force) { if(auto* body=get(id))body->accumulatedForce+=force; }
void PhysicsWorld::addImpulse(BodyId id, Vec3 impulse) { if(auto* body=get(id))body->velocity+=impulse*body->inverseMass; }
void PhysicsWorld::clear() { bodies_.clear(); index_.clear(); stats_={}; }
void PhysicsWorld::setSolverIterations(int iterations){ iterations_=std::clamp(iterations,1,32); }

void PhysicsWorld::step(float dt) {
    if(!(dt>0.0f) || dt>0.2f) return;
    stats_={};
    for(auto& b:bodies_) {
        if(b.isStatic()) { b.accumulatedForce={}; continue; }
        b.velocity+=(gravity_+b.accumulatedForce*b.inverseMass)*dt;
        b.velocity*=std::max(0.0f,1.0f-b.definition.linearDamping*dt);
        b.position+=b.velocity*dt;
        b.accumulatedForce={};
    }
    // Repeated sequential impulses: deliberately small, simple baseline solver.
    for(int iteration=0;iteration<iterations_;++iteration) {
        for(auto& b:bodies_) {
            if(!groundEnabled_ || b.isStatic()) continue;
            const float bottom=b.position.y-(b.definition.shape==ColliderShape::Sphere ?
                              b.definition.radius:b.definition.halfExtents.y);
            if(bottom<0.0f) {
                stats_.maximumPenetration=std::max(stats_.maximumPenetration,-bottom);
                ++stats_.contactsResolved;
                b.position.y-=bottom;
                if(b.velocity.y<0.0f) {
                    const float oldVy=b.velocity.y;
                    b.velocity.y=-oldVy*b.definition.restitution;
                    if(std::abs(b.velocity.y)<0.12f) b.velocity.y=0.0f;
                }
                const float f=std::max(0.0f,1.0f-2.0f*b.definition.friction*dt);
                b.velocity.x*=f;b.velocity.z*=f;
            }
        }
        for(std::size_t i=0;i<bodies_.size();++i) for(std::size_t j=i+1;j<bodies_.size();++j) {
            auto& a=bodies_[i];auto& b=bodies_[j];
            if(a.isStatic() && b.isStatic()) continue;
            ++stats_.candidatePairs;
            Contact c=detect(a,b);
            if(!c.touching) continue;
            stats_.maximumPenetration=std::max(stats_.maximumPenetration,c.penetration);
            ++stats_.contactsResolved;
            resolve(a,b,c);
        }
    }
}

void CharacterController::teleport(Vec3 position) {
    state.position=position;
    state.velocity={};
    state.grounded=(position.y<=0.0f);
}
void CharacterController::step(const CharacterInput& input,float yaw,float dt) {
    if(!(dt>0.0f)) return;
    float f=std::clamp(input.forward,-1.0f,1.0f);
    float s=std::clamp(input.strafe,-1.0f,1.0f);
    const float mag=std::sqrt(f*f+s*s);
    if(mag>1.0f){f/=mag;s/=mag;}
    const float sn=std::sin(yaw),cs=std::cos(yaw);
    const float speed=input.sprint?config.runSpeed:config.walkSpeed;
    const Vec3 target{(sn*f+cs*s)*speed,0.0f,(cs*f-sn*s)*speed};
    Vec3 change{target.x-state.velocity.x,0.0f,target.z-state.velocity.z};
    const float diff=length(change);
    const float accel=state.grounded?(mag>0.001f?config.acceleration:config.brakeAcceleration):config.airAcceleration;
    const float limit=accel*dt;
    if(diff>limit && diff>0.0f) change*=limit/diff;
    state.velocity.x+=change.x;
    state.velocity.z+=change.z;
    if(input.jumpPressed && state.grounded) {
        state.velocity.y=config.jumpSpeed;
        state.grounded=false;
    }
    state.velocity.y=std::max(-config.maxFallSpeed,state.velocity.y-config.gravity*dt);
    state.position+=state.velocity*dt;
    if(state.position.y<=0.0f) {
        state.position.y=0.0f;
        if(state.velocity.y<0.0f) state.velocity.y=0.0f;
        state.grounded=true;
    } else state.grounded=false;
}

} // namespace tramaxe
