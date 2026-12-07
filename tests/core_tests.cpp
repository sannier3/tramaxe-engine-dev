#include <tramaxe/Tramaxe.hpp>
#include <stdexcept>
#include <cmath>
#include <iostream>
#include <vector>

using namespace tramaxe;
static bool near(float a,float b,float tolerance=0.02f){return std::abs(a-b)<tolerance;}
#define CHECK(x) do { if(!(x)) throw std::runtime_error("Failed: " #x); } while(false)
int main() {
    CHECK(near(length({3,4,0}),5));
    CHECK(near(dot({1,2,3},{3,2,1}),10));
    CHECK(near(Quat::axisAngle({0,1,0},pi*0.5f).rotate({0,0,1}).x,1.0f));

    Scene scene;
    auto e1=scene.create({});auto e2=scene.create({});
    CHECK(e1!=e2 && scene.get(e1) && scene.get(e2));
    scene.get(e2)->definition.transform.position={1,2,3};
    CHECK(near(scene.get(e2)->definition.transform.position.y,2));
    CHECK(scene.destroy(e1) && !scene.get(e1));

    FixedStepper timer(1.0/120.0);
    int ticks=0;
    for(int i=0;i<60;++i) timer.tick(1.0/60.0,[&](float dt){CHECK(near(dt,1.0f/120.0f,0.0001f));++ticks;});
    CHECK(ticks==120);

    CharacterController player;
    for(int i=0;i<120;++i) player.step({.forward=1.0f},0,1.0f/120.0f);
    CHECK(player.state.position.z>2.0f && player.state.grounded);
    player.step({.jumpPressed=true},0,1.0f/120.0f);
    CHECK(player.state.position.y>0);
    for(int i=0;i<400;++i) player.step({},0,1.0f/120.0f);
    CHECK(player.state.grounded && near(player.state.position.y,0));

    PhysicsWorld world;
    BodyDef ball;
    ball.shape=ColliderShape::Sphere;
    ball.position={0,3,0};ball.radius=0.5f;
    ball.restitution=0;
    const BodyId ballId=world.createBody(ball);
    for(int i=0;i<300;++i)world.step(1.0f/120.0f);
    const auto* body=world.get(ballId);
    CHECK(body && near(body->position.y,0.5f,0.02f));

    BodyDef staticBox;
    staticBox.position={3,0.5f,0};staticBox.mass=0;
    const BodyId boxId=world.createBody(staticBox);
    CHECK(world.get(boxId)->isStatic());
    BodyDef movingBox;
    movingBox.position={3,3,0};movingBox.restitution=0;
    const BodyId upperId=world.createBody(movingBox);
    for(int i=0;i<500;++i)world.step(1.0f/120.0f);
    const auto* upper=world.get(upperId);
    CHECK(upper && upper->position.y>=1.48f && upper->position.y<1.6f);

    world.clear();world.setGravity({0,0,0});world.setGroundEnabled(false);
    BodyDef a;a.position={0,0,0};a.radius=0.5f;a.shape=ColliderShape::Sphere;a.restitution=0.8f;
    BodyDef b=a;b.position={0.9f,0,0};
    auto aId=world.createBody(a);auto bId=world.createBody(b);
    world.get(aId)->velocity={2,0,0};world.get(bId)->velocity={-2,0,0};
    world.step(1.0f/120.0f);
    CHECK(world.get(aId)->position.x<world.get(bId)->position.x);
    CHECK(world.get(aId)->velocity.x<0 && world.get(bId)->velocity.x>0);
    world.addImpulse(aId,{0,4,0});
    CHECK(world.get(aId)->velocity.y>3.9f);
    CHECK(world.destroyBody(aId) && !world.get(aId));

    // Dense storage: O(1) lookups stay valid after swap-and-pop removals.
    {
        Scene many;
        std::vector<EntityId> ids;
        for(int i=0;i<1000;++i){EntityDef d;d.transform.position={float(i),0,0};ids.push_back(many.create(d));}
        for(int i=0;i<1000;i+=3) CHECK(many.destroy(ids[std::size_t(i)]));
        CHECK(!many.destroy(ids[0]));
        for(int i=0;i<1000;++i) {
            const Entity* e=many.get(ids[std::size_t(i)]);
            if(i%3==0) CHECK(e==nullptr);
            else CHECK(e && e->id==ids[std::size_t(i)] && near(e->definition.transform.position.x,float(i)));
        }
        CHECK(many.size()==666);
        many.clear();
        CHECK(many.size()==0 && !many.get(ids[1]));
        CHECK(many.create({})>ids.back()); // ids are never reused

        PhysicsWorld bodiesWorld;
        const BodyId b1=bodiesWorld.createBody({}),b2=bodiesWorld.createBody({}),b3=bodiesWorld.createBody({});
        CHECK(bodiesWorld.destroyBody(b1) && !bodiesWorld.get(b1));
        CHECK(bodiesWorld.get(b2) && bodiesWorld.get(b2)->id==b2 && bodiesWorld.get(b3)->id==b3);
    }

    std::cout << "Tramaxe Engine core tests OK\n";
}
