// [CHOSEN, not recovered] implementation split of the attested ParticleSystemManager.cpp.
// PE 100D3FB0/44A0/4500/3F30/4FD0/4820/5150/6310, read in full. Renderer-only helpers;
// the dedicated ELF exposes the caller interface, not these simulation bodies.

inline unsigned int psmScaledInstanceOffset(unsigned int offset)
{
#if defined(_M_IX86) || defined(__i386__)
    return offset;
#else
    return 8u + (offset - 4u) * 2u;
#endif
}

template<class T> T& psmRuntimeField(void* object, unsigned int offset)
{ return *reinterpret_cast<T*>(static_cast<unsigned char*>(object) + offset); }

template<class T> T& psmRuntimeField(IParticleSystemInstance* instance, unsigned int offset)
{ return *reinterpret_cast<T*>(reinterpret_cast<unsigned char*>(instance) + psmScaledInstanceOffset(offset)); }

template<class T> const T& psmRuntimeField(const IParticleSystemInstance* instance, unsigned int offset)
{ return *reinterpret_cast<const T*>(reinterpret_cast<const unsigned char*>(instance) + psmScaledInstanceOffset(offset)); }

vc71::set_layout& psmReclassification(ParticleSystemManager* self)
{ return *reinterpret_cast<vc71::set_layout*>(self->m_pendingReclassificationTree); }

void psmPush(ParticleSystemInstanceList& list, IParticleSystemInstance* instance)
{ vc71::vectorRef<IParticleSystemInstance*>(&list).push_back(instance); }

// The renderer Debug stream is still a named boundary on the shipped invalid-state assertions.
// Valid scheduling does not pass through these sites. [FRONTIER]
void psmRuntimeError(ParticleSystemManager* self, const char* message)
{
    RD9_FRONTIER_AT(message, self, 0);
    std::abort();
}

// Add first, then classify. A trail forcibly clears both first-person flags.
void psmAddActive(ParticleSystemManager* self, IParticleSystemInstance* instance, bool firstPerson)
{
    if (psmRuntimeField<unsigned char>(instance, 4))
        psmRuntimeError(self, "dice::hfe::geom::ParticleSystemManager::addActiveInstance "
                             "(Debug: Trying to add instance twice)");
    if (instance->getEffectController())
        instance->getEffectController()->addNumEmittersPlaying();
    psmRuntimeField<unsigned char>(instance, 4) = 1;
    psmRuntimeField<unsigned char>(instance, 6) = firstPerson;
    psmRuntimeField<unsigned char>(instance, 7) = firstPerson;
    const bool water = instance->getWaterSide();
    const int type = instance->reserved01();
    int bucket;
    switch (type)
    {
    case 0: case 3: bucket = firstPerson ? 7 : 1 + water; break;
    case 1: bucket = firstPerson ? 9 : 3 + water; break;
    case 2: bucket = 5 + water; break;
    case 4: bucket = firstPerson ? 8 : 0; break;
    default:
        psmRuntimeError(self, "dice::hfe::geom::ParticleSystemManager::addActiveInstance "
                             "(Debug: Invalid template type)");
        return;
    }
    ParticleSystemInstanceList& list = self->m_renderBuckets[bucket];
    if (!firstPerson || type == 2)
        for (IParticleSystemInstance** cursor = list.first; cursor != list.last; ++cursor)
            if (*cursor == instance)
                psmRuntimeError(self, "dice::hfe::geom::ParticleSystemManager::addActiveInstance "
                                     "(Debug: Blah already added)");
    psmPush(list, instance);
    if (type == 2)
    {
        psmRuntimeField<unsigned char>(instance, 6) = 0;
        psmRuntimeField<unsigned char>(instance, 7) = 0;
    }
}

// PE 100D44A0 has no deduplication or flag write.
void psmQueueInactive(ParticleSystemManager* self, IParticleSystemInstance* instance)
{ psmPush(self->m_pendingClassification, instance); }

// Pending-list end and selected bucket storage are reread after callbacks.
void psmRemoveActive(ParticleSystemManager* self, bool preserveReclassification)
{
    for (IParticleSystemInstance** cursor = self->m_pendingClassification.first;
         cursor != self->m_pendingClassification.last; ++cursor)
    {
        IParticleSystemInstance* const instance = *cursor;
        int bucket;
        if (psmRuntimeField<unsigned char>(instance, 6))
        {
            switch (instance->reserved01())
            {
            case 0: case 3: bucket = 7; break;
            case 1: bucket = 9; break;
            case 4: bucket = 8; break;
            case 2:
                psmRuntimeError(self, "dice::hfe::geom::ParticleSystemManager::removeActiveInstances "
                                     "(Debug: Trail should not be 1p)");
                return;
            default:
                psmRuntimeError(self, "dice::hfe::geom::ParticleSystemManager::removeActiveInstances "
                                     "(Debug: Invalid template type)");
                return;
            }
        }
        else
        {
            const bool water = instance->getWaterSide();
            switch (instance->reserved01())
            {
            case 0: case 3: bucket = 1 + water; break;
            case 1: bucket = 3 + water; break;
            case 2: bucket = 5 + water; break;
            case 4: bucket = 0; break;
            default:
                psmRuntimeError(self, "dice::hfe::geom::ParticleSystemManager::removeActiveInstances "
                                     "(Debug: Invalid template type)");
                return;
            }
        }
        if (!preserveReclassification)
            vc71::setEraseValue(psmReclassification(self), instance);
        ParticleSystemInstanceList& list = self->m_renderBuckets[bucket];
        for (unsigned int i = 0; i < list.size(); ++i)
            if (list.first[i] == instance)
            {
                psmRuntimeField<unsigned char>(instance, 4) = 0;
                if (instance->getEffectController())
                    instance->getEffectController()->decNumEmittersPlaying();
                list.first[i] = list.last[-1];
                if (list.size()) --list.last;
                break;
            }
    }
    self->m_pendingClassification.last = self->m_pendingClassification.first;
}

// destroy only entries still present in the master list; duplicates are harmless.
void psmDrainDestroy(ParticleSystemManager* self)
{
    for (IParticleSystemInstance** cursor = self->m_pendingDestroy.first;
         cursor != self->m_pendingDestroy.last; ++cursor)
    {
        IParticleSystemInstance* const instance = *cursor;
        for (unsigned int i = 0; i < self->m_instances.size(); ++i)
            if (self->m_instances.first[i] == instance)
            {
                self->m_instances.first[i] = self->m_instances.last[-1];
                --self->m_instances.last;
                // Guarantee no stale bucket or reclassification entry survives instance destruction.
                if (instance)
                {
                    vc71::setEraseValue(psmReclassification(self), instance);
                    for (unsigned int b = 0; b < 10; ++b)
                    {
                        ParticleSystemInstanceList& bucket = self->m_renderBuckets[b];
                        for (unsigned int j = 0; j < bucket.size(); )
                        {
                            if (bucket.first[j] == instance)
                            {
                                bucket.first[j] = bucket.last[-1];
                                --bucket.last;
                            }
                            else
                            {
                                ++j;
                            }
                        }
                    }
                    instance->destroy();
                }
                break;
            }
    }
    self->m_pendingDestroy.last = self->m_pendingDestroy.first;
}

void psmReclassify(ParticleSystemManager* self)
{
    vc71::set_layout& pending = psmReclassification(self);
    for (vc71::set_node* n = pending.begin(); n != pending.end(); n = vc71::set_layout::next(n))
        psmPush(self->m_pendingClassification, reinterpret_cast<IParticleSystemInstance*>(n->key));
    psmRemoveActive(self, true);
    for (vc71::set_node* n = pending.begin(); n != pending.end(); n = vc71::set_layout::next(n))
    {
        IParticleSystemInstance* const instance = reinterpret_cast<IParticleSystemInstance*>(n->key);
        psmAddActive(self, instance, psmRuntimeField<unsigned char>(instance, 7) != 0);
    }
    pending.clear();
}

// reverse snapshot traversal, reread storage per element, skip only byte +5.
void psmUpdateBucket(ParticleSystemInstanceList& list, float dt)
{
    for (int i = static_cast<int>(list.size()) - 1; i >= 0; --i)
    {
        IParticleSystemInstance* const instance = list.first[i];
        if (!psmRuntimeField<unsigned char>(instance, 5)) instance->reserved41(dt);
    }
}

struct PsmViewContext
{
    dx9rend::IRenderView* view;
    Vec3 position;
    float scaleX, scaleY;
    explicit PsmViewContext(dx9rend::IRenderView* value) : view(value)
    {
        const float* const matrix = reinterpret_cast<const float*>(view->getViewMatrixPtr());
        position.x = matrix[12]; position.y = matrix[13]; position.z = matrix[14];
        const float halfFov = static_cast<float>(static_cast<double>(view->getFov()) * 0.5);
        scaleX = static_cast<float>(1.0 / ::tan(static_cast<double>(view->getFov()) * 0.5));
        scaleY = static_cast<float>(1.0 / ::tan(static_cast<double>(halfFov)));
        const float scaledAspect = static_cast<float>(static_cast<double>(view->getAspect()) * 1.05f);
        const float x = static_cast<float>(static_cast<double>(scaledAspect) / view->getFov());
        const double y = static_cast<double>(1.05f) / view->getFov();
        scaleX = static_cast<float>(static_cast<double>(x) * scaleX);
        scaleY = static_cast<float>(y * scaleY);
    }
};

// PE 10176A50/10178310/101799C0, with the identical aabb test at 10175C80. These three
// descriptor helpers differ only in their descriptor LOD-index offset (64/6C/68).
double psmCoverage(IParticleSystemInstance* instance, const PsmViewContext& context,
                   unsigned int lodOffset)
{
    auto d = [instance](unsigned int idx) -> float {
        return psmRuntimeField<float>(instance, idx * 4u);
    };
    const Vec3& p = context.position;
    if (p.x >= d(63) && p.y >= d(64) && p.z >= d(65)
        && p.x <= d(66) && p.y <= d(67) && p.z <= d(68))
        return 1.0;
    const double height = static_cast<double>(d(67)) - d(64);
    const float h = static_cast<float>(height), depth = d(68) - d(65);
    const double radius = d(72) * static_cast<double>(
        height > static_cast<double>(d(66)) - d(63) && h > depth
            ? context.scaleY : context.scaleX);
    const float dx = p.x - d(69);
    const double dy = static_cast<double>(p.y) - d(70), dz = static_cast<double>(p.z) - d(71);
    const float distance = static_cast<float>(::sqrt(dz * dz + dy * dy + static_cast<double>(dx) * dx));
    void* const descriptor = psmRuntimeField<void*>(instance, 0x2C);
    const int lod = psmRuntimeField<int>(descriptor, lodOffset);
    ParticleSystemManager* const published = reinterpret_cast<ParticleSystemManager*>(g_ParticleSystemManager);
    const float nearDistance = published->m_nearDistances[lod];
    double nearCoverage = 1.0;
    if (distance > nearDistance)
    {
        double amount = (static_cast<double>(distance) - nearDistance) * published->m_inverseNearRanges[lod];
        if (amount > 1.0) amount = 1.0;
        nearCoverage = (1.0 - amount) * (1.0 - amount);
    }
    const double result = radius / distance + nearCoverage;
    return result > 1.0 ? 1.0 : result;
}

void psmPrepareBucket(ParticleSystemInstanceList& list, const PsmViewContext& context, int type)
{
    IParticleSystemInstance** const end = list.last;
    for (IParticleSystemInstance** cursor = list.first; cursor != end; ++cursor)
        if ((*cursor)->reserved01() == type)
        {
            IParticleSystemInstance* const instance = *cursor;
            if (instance->reserved10() && instance->reserved05())
                psmRuntimeField<float>(instance, type == 1 ? 0x12C : 0x134) = static_cast<float>(
                    psmCoverage(instance, context, type == 0 ? 0x64 : type == 4 ? 0x6C : 0x68));
        }
}

void psmPrepareClassifiedVectors(ParticleSystemManager* self, dx9rend::IRenderView* view)
{
    const PsmViewContext context(view);
    psmPrepareBucket(self->m_renderBuckets[2], context, 0);
    psmPrepareBucket(self->m_renderBuckets[1], context, 0);
    psmPrepareBucket(self->m_renderBuckets[7], context, 0);
    psmPrepareBucket(self->m_renderBuckets[0], context, 4);
    psmPrepareBucket(self->m_renderBuckets[8], context, 4);
    psmPrepareBucket(self->m_renderBuckets[4], context, 1);
    psmPrepareBucket(self->m_renderBuckets[3], context, 1);
    psmPrepareBucket(self->m_renderBuckets[9], context, 1);
}
