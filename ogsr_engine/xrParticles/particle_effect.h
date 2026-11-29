#pragma once

namespace PAPI
{
// A effect of particles - Info and an array of Particles
struct ParticleEffect
{
    u32 p_count; // Number of particles currently existing.
    u32 max_particles; // Max particles allowed in effect.
    u32 particles_allocated; // Actual allocated size.
    Particle* particles; // Actually, num_particles in size
    OnBirthParticleCB b_cb;
    OnDeadParticleCB d_cb;
    void* owner;
    u32 param;

    // OP22 (29.11 gamma): снимок по индексам эффекта. У новых частиц после снимка истории ещё нет.
    xr_vector<ParticleSpriteState> previous_sprites;

public:
    ParticleEffect(int mp)
    {
        owner = nullptr;
        param = 0;
        b_cb = nullptr;
        d_cb = nullptr;
        p_count = 0;
        max_particles = mp;
        particles_allocated = max_particles;

        particles = xr_alloc<Particle>(max_particles);
    }
    ~ParticleEffect() { xr_free(particles); }
    IC int Resize(u32 max_count)
    {
        // Reducing max.
        if (particles_allocated >= max_count)
        {
            max_particles = max_count;

            // May have to kill particles.
            if (p_count > max_particles)
                p_count = max_particles;

            // OP22 (29.11 gamma): после сокращения хвост истории больше не соответствует частицам.
            if (previous_sprites.size() > p_count)
                previous_sprites.resize(p_count);

            return max_count;
        }

        // Allocate particles.
        Particle* new_particles = xr_alloc<Particle>(max_count);
        if (!new_particles)
        {
            // ERROR - Not enough memory. Just give all we've got.
            max_particles = particles_allocated;
            return max_particles;
        }

        std::memcpy(new_particles, particles, p_count * sizeof(Particle));
        xr_free(particles);

        particles = new_particles;

        max_particles = max_count;
        particles_allocated = max_count;
        return max_count;
    }
    IC void Remove(int i)
    {
        if (0 == p_count)
            return;
        Particle& m = particles[i];
        if (d_cb)
            d_cb(owner, param, m, i);
        m = particles[--p_count]; // не менять правило удаления !!! (dependence ParticleGroup)
        // OP22 (29.11 gamma): переносим снимок последней частицы вместе с ней.
        if (static_cast<u32>(i) < previous_sprites.size())
        {
            if (p_count < previous_sprites.size())
            {
                previous_sprites[i] = previous_sprites.back();
                previous_sprites.pop_back();
            }
            else
            {
                previous_sprites[i].valid = false;
            }
        }
        // Msg( "pDel() : %u" , p_count );
    }

    IC BOOL Add(const pVector& pos, const pVector& posB, const pVector& size, const pVector& rot, const pVector& vel, u32 color, const float age = 0.0f, u16 frame = 0,
                u16 flags = 0)
    {
        if (p_count >= max_particles)
            return FALSE;
        else
        {
            Particle& P = particles[p_count];
            P.pos = pos;
            P.posB = posB;
            P.size = size;
            P.rot.x = rot.x;
            P.vel = vel;
            float f = float(1.0) / float(255.0);
            P.colorA = f * ((color >> 24) & 0xff);
            P.colorR = f * ((color >> 16) & 0xff);
            P.colorG = f * ((color >> 8) & 0xff);
            P.colorB = f * ((color >> 0) & 0xff);
            P.age = age;
            P.frame = frame;
            P.flags.assign(flags);
            if (b_cb)
                b_cb(owner, param, P, p_count);
            p_count++;
            // Msg( "pAdd() : %u" , p_count );
            return TRUE;
        }
    }
};
}; // namespace PAPI
