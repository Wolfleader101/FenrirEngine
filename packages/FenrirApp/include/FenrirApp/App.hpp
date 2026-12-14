#pragma once

// FenrirApp's role hook (FenrirTypes/RoleHooks.hpp): a generated registration lists this header in its
// `[registration] includes`, so the hook it calls for each `app-resource` type is AttachAppResource below, not the
// no-op its generated header would otherwise define.
#define FENRIR_TYPES_ATTACH_APP_RESOURCE_DEFINED

#include <memory>

#include "FenrirLogger/ILogger.hpp"
#include "FenrirScene/Scene.hpp"
#include "FenrirScheduler/Scheduler.hpp"
#include "FenrirTime/Time.hpp"
#include "FenrirTypes/RoleHooks.hpp"
#include "FenrirTypes/TypeDescription.hpp"
#include "FenrirTypes/TypeRegistry.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Fenrir
{

    /**
     * @brief The cursor of a reader that has not read yet. Its first read starts at the oldest event the queue still
     * holds and reports no misses: events sent before the reader existed are not ones it missed.
     */
    inline constexpr std::size_t NewReaderCursor = static_cast<std::size_t>(-1);

    /**
     * @brief What one type-erased read through a cursor yields (IEventQueue::ReadRawAfter): the events sent since the
     * previous read, oldest first, as up to two arrays of EventSize()-byte elements in the queue's buffers (nothing is
     * copied). Valid until the queue is next sent to or swapped. The byte form of EventRange.
     */
    struct RawEventRange
    {
        const void* older = nullptr;
        std::size_t olderCount = 0;
        const void* newer = nullptr;
        std::size_t newerCount = 0;
        /** @brief How many events were dropped before the reader got to them (it went two swaps without reading). */
        std::size_t missed = 0;

        [[nodiscard]] std::size_t Count() const noexcept
        {
            return olderCount + newerCount;
        }
    };

    namespace Detail
    {
        /**
         * @brief Where a queue's two buffers sit in the count of every event it was ever sent, and the arithmetic of
         * reading them through a cursor. Shared by EventQueue<T> and the App's queues of events known only by their
         * layout, so both rotate and read alike.
         */
        class EventCursor
        {
          public:
            /** @brief What one read through a cursor yields: how many events to skip at the start of each buffer, and
             * how many were dropped before the reader got to them. */
            struct Read
            {
                std::size_t olderSkip = 0;
                std::size_t newerSkip = 0;
                std::size_t missed = 0;
            };

            /** @brief The buffers swapped: the current one, holding `currentCount` events, became the older one. */
            void Swap(std::size_t currentCount) noexcept
            {
                const std::size_t sent = m_currentStart + currentCount;
                m_previousStart = m_currentStart;
                m_currentStart = sent;
            }

            /**
             * @brief Reads the events sent after the first `seen` (NewReaderCursor for a reader that has not read)
             * from buffers holding `previousCount` and `currentCount` events, and moves `seen` past them.
             */
            [[nodiscard]] Read ReadAfter(std::size_t& seen, std::size_t previousCount,
                                         std::size_t currentCount) const noexcept
            {
                if (seen == NewReaderCursor)
                {
                    seen = m_previousStart;
                }
                const std::size_t from = std::max(seen, m_previousStart);
                Read read;
                read.olderSkip = std::min(from - m_previousStart, previousCount);
                read.newerSkip = std::min(from > m_currentStart ? from - m_currentStart : 0, currentCount);
                read.missed = m_previousStart > seen ? m_previousStart - seen : 0;
                seen = m_currentStart + currentCount;
                return read;
            }

          private:
            // How many events were sent to the queue before the first event of each buffer.
            std::size_t m_previousStart = 0;
            std::size_t m_currentStart = 0;
        };

        /**
         * @brief Sends an event by calling `send`: now, or, from a system the scheduler runs in parallel, after its
         * batch (SendBuffer). Every send to an App's event queues goes through it.
         */
        template <typename Send>
        void SendOrHold(Send&& send)
        {
            if (SendBuffer* buffer = SendBuffer::OfThisThread())
            {
                buffer->Add(std::forward<Send>(send));
                return;
            }
            send();
        }
    } // namespace Detail

    /**
     * @brief Interface for event queues
     * This is needed because we need to store different event queues in a single container
     */
    struct IEventQueue
    {
        /**
         * @brief Destroy the IEventQueue object
         *
         */
        virtual ~IEventQueue() = default;

      public:
        /**
         * @brief Swaps the two buffers, dropping the older one's events. The App does this at the end of each frame
         * that ran a tick.
         */
        virtual void Swap() = 0;

        /**
         * @name Type-erased access
         * For code that knows an event by its name and layout rather than its C++ type (scripting). A queue of events
         * that are not trivially copyable has an EventSize() of zero and cannot be used this way.
         * @{
         */

        /** @brief Bytes in one event, or zero if the events cannot be copied byte by byte. */
        [[nodiscard]] virtual std::size_t EventSize() const noexcept = 0;

        /** @brief Alignment of one event. */
        [[nodiscard]] virtual std::size_t EventAlignment() const noexcept = 0;

        /** @brief Copies one event (EventSize() bytes) into the queue's current frame. False if the queue has no byte
         * size. From a system the scheduler runs in parallel, the copy is held and sent after the batch, as
         * App::SendEvent does. */
        virtual bool SendRaw(const void* event) = 0;

        /**
         * @brief The events sent after the first `seen` this queue was ever sent, oldest first; moves `seen` past them.
         * The cursor of an EventReader, for code that knows the event only by its layout: the caller keeps `seen` (one
         * per reader, starting at NewReaderCursor), so readers never share state. An empty range if the queue has no
         * byte size.
         */
        [[nodiscard]] virtual RawEventRange ReadRawAfter(std::size_t& seen) const = 0;
        /** @} */
    };

    /**
     * @brief The events one read of an EventReader yields: those sent since its previous read, oldest first, as up to
     * two ranges into the queue's buffers (nothing is copied). Valid until the queue is next sent to or swapped, so
     * for the rest of the system that read it unless that system sends events of the same type.
     *
     * @tparam TEvent the type of event
     */
    template <typename TEvent>
    class EventRange
    {
      public:
        /** @brief Walks the older range, then the newer one. */
        class Iterator
        {
          public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = TEvent;
            using difference_type = std::ptrdiff_t;
            using pointer = const TEvent*;
            using reference = const TEvent&;

            Iterator() = default;
            Iterator(const TEvent* at, const TEvent* end, const TEvent* next, const TEvent* nextEnd)
                : m_at(at), m_end(end), m_next(next), m_nextEnd(nextEnd)
            {
                SkipEmpty();
            }

            reference operator*() const
            {
                return *m_at;
            }
            pointer operator->() const
            {
                return m_at;
            }
            Iterator& operator++()
            {
                ++m_at;
                SkipEmpty();
                return *this;
            }
            Iterator operator++(int)
            {
                Iterator before = *this;
                ++*this;
                return before;
            }
            friend bool operator==(const Iterator& a, const Iterator& b)
            {
                return a.m_at == b.m_at;
            }

          private:
            const TEvent* m_at = nullptr;
            const TEvent* m_end = nullptr;
            const TEvent* m_next = nullptr;
            const TEvent* m_nextEnd = nullptr;

            // At the end of the first range, carry on into the second.
            void SkipEmpty()
            {
                if (m_at == m_end && m_next != m_nextEnd)
                {
                    m_at = m_next;
                    m_end = m_nextEnd;
                    m_next = m_nextEnd;
                }
            }
        };

        EventRange() = default;
        EventRange(std::span<const TEvent> older, std::span<const TEvent> newer, std::size_t missed)
            : m_older(older), m_newer(newer), m_missed(missed)
        {
        }

        /** @brief The first event, the oldest. */
        [[nodiscard]] Iterator begin() const
        {
            return {m_older.data(), m_older.data() + m_older.size(), m_newer.data(), m_newer.data() + m_newer.size()};
        }
        /** @brief Past the last event, the newest. */
        [[nodiscard]] Iterator end() const
        {
            const TEvent* last = m_newer.data() + m_newer.size();
            if (m_newer.empty())
            {
                last = m_older.data() + m_older.size();
            }
            return {last, last, last, last};
        }

        /** @brief How many events the read yielded. */
        [[nodiscard]] std::size_t size() const noexcept
        {
            return m_older.size() + m_newer.size();
        }
        /** @brief Whether the read yielded no events. */
        [[nodiscard]] bool empty() const noexcept
        {
            return size() == 0;
        }

        /**
         * @brief How many events were dropped before the reader got to them: it went two swaps without reading. Zero
         * for a reader that reads at least once per swap.
         */
        [[nodiscard]] std::size_t Missed() const noexcept
        {
            return m_missed;
        }

        /** @brief The part of the events in the older of the queue's buffers: the oldest of them. */
        [[nodiscard]] std::span<const TEvent> Older() const noexcept
        {
            return m_older;
        }

        /** @brief The part of the events in the newer of the queue's buffers, after those in Older(). */
        [[nodiscard]] std::span<const TEvent> Newer() const noexcept
        {
            return m_newer;
        }

      private:
        std::span<const TEvent> m_older;
        std::span<const TEvent> m_newer;
        std::size_t m_missed = 0;
    };

    /**
     * @brief A queue for events of a specific type
     *
     * @tparam TEvent the type of event
     */
    template <typename TEvent>
    class EventQueue : public IEventQueue
    {
      public:
        /**
         * @brief Send an event to the queue
         *
         * @param event the event
         */
        void Send(const TEvent& event)
        {
            currentBuffer.push_back(event);
        }

        void Swap() override
        {
            // clear the older buffer, then swap: current becomes previous, and previous becomes the new current
            cursor.Swap(currentBuffer.size());
            previousBuffer.clear();
            std::swap(currentBuffer, previousBuffer);
        }

        /**
         * @brief The events sent after the first `seen` this queue was ever sent, oldest first; moves `seen` past
         * them. The cursor of an EventReader; NewReaderCursor for one that has not read yet.
         */
        EventRange<TEvent> ReadAfter(std::size_t& seen) const
        {
            const Detail::EventCursor::Read read = cursor.ReadAfter(seen, previousBuffer.size(), currentBuffer.size());
            return {std::span<const TEvent>(previousBuffer).subspan(read.olderSkip),
                    std::span<const TEvent>(currentBuffer).subspan(read.newerSkip), read.missed};
        }

        // Events that can be copied as bytes (and so sent and read by code that knows only their layout).
        static constexpr bool ByteCopyable =
            std::is_trivially_copyable_v<TEvent> && std::is_default_constructible_v<TEvent>;

        [[nodiscard]] std::size_t EventSize() const noexcept override
        {
            return ByteCopyable ? sizeof(TEvent) : 0;
        }

        [[nodiscard]] std::size_t EventAlignment() const noexcept override
        {
            return alignof(TEvent);
        }

        bool SendRaw(const void* event) override
        {
            if constexpr (ByteCopyable)
            {
                TEvent copy;
                std::memcpy(&copy, event, sizeof(TEvent));
                Detail::SendOrHold([this, copy] { Send(copy); });
                return true;
            }
            else
            {
                (void)event;
                return false;
            }
        }

        [[nodiscard]] RawEventRange ReadRawAfter(std::size_t& seen) const override
        {
            if constexpr (ByteCopyable)
            {
                const EventRange<TEvent> events = ReadAfter(seen);
                return {events.Older().data(), events.Older().size(), events.Newer().data(), events.Newer().size(),
                        events.Missed()};
            }
            else
            {
                (void)seen;
                return {};
            }
        }

      private:
        std::vector<TEvent> currentBuffer;
        std::vector<TEvent> previousBuffer;
        Detail::EventCursor cursor;
    };

    class App;

    /**
     * @brief A registered app resource type's doors over an app, for code that knows the type only by name: `find` is
     * `TryGetResource<T>()`, `add` a default-constructed `AddResource<T>()` and `remove` `RemoveResource<T>()`, with
     * the resource as an untyped pointer.
     */
    struct AppResourceDoors
    {
        void* (*find)(App& app) = nullptr;
        void* (*add)(App& app) = nullptr;
        void (*remove)(App& app) = nullptr;
    };

    /**
     * @brief The attachment tag FenrirApp hangs a registered app resource type's doors under (ADR-0074), which App's
     * named FindResource, AddResource and RemoveResource open.
     */
    struct AppResourceAttachment
    {
        using Value = AppResourceDoors;
    };

    /**
     * @brief The main app class
     *
     * This class is responsible for running the update loop and managing the scheduler
     * It is also responsible for setup of all of the modular engine systems passed in, and handling all events
     *
     * **Packages.** An engine package is turned on with `X::Install(App&, XConfig)`, which adds its systems and returns
     * a move-only owner the app keeps, destroyed before the App. State the package keeps for the whole app (input
     * devices, the asset store, a window's state) is an app resource (AddResource), and state it keeps per scene is a
     * scene resource; the owner holds the App and reaches its state through it, so the owner can be moved. When a
     * package cannot start, `Install` logs one diagnostic saying why and returns an owner whose `IsValid()` is false:
     * it has added no systems and its calls do nothing, so the app keeps running without that package. FenrirPhysics
     * and FenrirScripting predate this and keep their own shapes (`Scripting::IsRunning`).
     *
     * **Types.** The App's first app resource is its `TypeRegistry` (FenrirTypes, ADR-0074), reached through
     * `GetResource<TypeRegistry>()`: the constructor registers the types of the packages beneath `Install` (FenrirMath,
     * FenrirECS and FenrirApp; FenrirScene describes none) before any scene exists, and every `Install` registers its
     * own package's types first, so the registry knows a type by the name a file spells once its package is on. A
     * second `Install` registers nothing again. What the registry refuses it reports through the App's logger. The
     * registrations hang each type's role facts on it: code holding only a name reaches a component through
     * `ComponentType::ForName`, a scene resource through Scene's named doors and an app resource through the App's
     * (FindResource, AddResource and RemoveResource taking the registry and a name).
     */
    class App
    {
      public:
        /**
         * @brief Construct a new App object
         *
         * @param logger the logger to use
         */
        App(std::unique_ptr<ILogger> logger);

        /**
         * @brief Construct a new App object whose parallel systems run on `workerThreads` worker threads (at least
         * one), rather than one per hardware thread
         *
         * @param logger the logger to use
         * @param workerThreads the number of worker threads
         */
        App(std::unique_ptr<ILogger> logger, std::size_t workerThreads);

        /** @brief The worker threads parallel systems run on, shared with engine work such as physics. */
        [[nodiscard]] ThreadPool& GetThreadPool() noexcept
        {
            return m_scheduler.GetThreadPool();
        }

        /**
         * @brief Add systems to the scheduler that run in parallel, on worker threads (see AddSystem)
         *
         * @param priority the priority of the systems
         * @param systems the system functions
         * @return App& the app
         */
        App& AddSystems(SchedulePriority priority, std::initializer_list<SystemFunc> systems);

        /**
         * @brief Add systems to the scheduler that run sequentially, on the thread that runs the app (see
         * AddSequentialSystem)
         *
         * @param priority the priority of the systems
         * @param systems the system functions
         * @return App& the app
         */
        App& AddSequentialSystems(SchedulePriority priority, std::initializer_list<SystemFunc> systems);

        /**
         * @brief Add a system to the scheduler that runs in parallel with the phase's other parallel systems, on a
         * worker thread. Not for systems that touch SDL or the GPU, which must run on the main thread: add those with
         * AddSequentialSystem. (The init phases run only systems added this way, one after another on the app's
         * thread.)
         *
         * @param priority the priority of the system
         * @param system the system function
         * @return App& the app
         */
        App& AddSystem(SchedulePriority priority, SystemFunc system);

        /**
         * @brief Add a system to the scheduler that runs after the phase's parallel systems, one after another in the
         * order added, on the thread that runs the app (Run or RunFrame's caller): the main thread. Systems that touch
         * SDL or the GPU (a window's event pump, input dispatch, which may reach SDL through input routers) and every
         * Render system must be added this way.
         *
         * @param priority the priority of the system
         * @param system the system function
         * @return App& the app
         */
        App& AddSequentialSystem(SchedulePriority priority, SystemFunc system);

        /**
         * @brief The app's resource of type `T`: state a package keeps for the whole app, one value per type. The app
         * must have one (TryGetResource asks).
         */
        template <typename T>
        [[nodiscard]] T& GetResource()
        {
            T* resource = TryGetResource<T>();
            assert(resource != nullptr && "App::GetResource: the app has no resource of this type");
            return *resource;
        }

        /** @copydoc GetResource */
        template <typename T>
        [[nodiscard]] const T& GetResource() const
        {
            const T* resource = TryGetResource<T>();
            assert(resource != nullptr && "App::GetResource: the app has no resource of this type");
            return *resource;
        }

        /**
         * @brief The app's resource of type `T`, or null if it has none. The pointer stays valid until the resource is
         * replaced or removed, or the App ends.
         */
        template <typename T>
        [[nodiscard]] T* TryGetResource()
        {
            const auto it = m_resources.find(std::type_index(typeid(T)));
            return it == m_resources.end() ? nullptr : static_cast<T*>(it->second.get());
        }

        /** @copydoc TryGetResource */
        template <typename T>
        [[nodiscard]] const T* TryGetResource() const
        {
            const auto it = m_resources.find(std::type_index(typeid(T)));
            return it == m_resources.end() ? nullptr : static_cast<const T*>(it->second.get());
        }

        /**
         * @brief Constructs the app's resource of type `T` from `args`, replacing (and destroying) any it already had.
         * The new resource is constructed before the old one is destroyed. It is destroyed when the App ends, before
         * its scenes. Add and remove resources outside parallel systems; any system may get them.
         */
        template <typename T, typename... Args>
        T& AddResource(Args&&... args)
        {
            ResourcePtr resource(new T(std::forward<Args>(args)...), &DestroyResource<T>);
            T& added = *static_cast<T*>(resource.get());
            m_resources.insert_or_assign(std::type_index(typeid(T)), std::move(resource));
            return added;
        }

        /** @brief Destroys the app's resource of type `T`. Does nothing if the app has none. */
        template <typename T>
        void RemoveResource()
        {
            m_resources.erase(std::type_index(typeid(T)));
        }

        /**
         * @brief The app's resource of the app resource type registered under `name` (canonical or former), as
         * TryGetResource of that type gives it; null when the app has none, or when `name` is no registered app
         * resource type's. Reports nothing.
         */
        [[nodiscard]] void* FindResource(const TypeRegistry& registry, std::string_view name);

        /**
         * @brief Default-constructs the app's resource of the app resource type registered under `name`, as
         * AddResource of that type does, and gives it; null, adding nothing, when `name` is no registered app resource
         * type's. Reports nothing.
         */
        void* AddResource(const TypeRegistry& registry, std::string_view name);

        /**
         * @brief Destroys the app's resource of the app resource type registered under `name`, as RemoveResource of
         * that type does. Does nothing when the app has none, or when `name` is no registered app resource type's.
         * Reports nothing.
         */
        void RemoveResource(const TypeRegistry& registry, std::string_view name);

        /**
         * @brief Get the Logger object
         *
         * @return const std::unique_ptr<ILogger>& the logger
         */
        const std::unique_ptr<ILogger>& Logger() const;

        /**
         * @brief Run the app and start update loop
         *
         */
        void Run();

        /**
         * @brief Runs one frame as if `deltaTime` seconds had passed: adds it to the accumulator and runs the fixed
         * step as many times as that covers. Reads no clock, so a test can drive the app deterministically. The first
         * frame (from here or from Run) runs the PreInit, Init and PostInit phases first; later frames do not. After
         * its last phase, a frame applies the scene requests made so far (RequestChangeActiveScene).
         */
        void RunFrame(double deltaTime);

        /**
         * @brief Runs the Exit phase. Run does this when it stops; code that drives the app with RunFrame calls it
         * when it is done with the app.
         */
        void RunExit();

        /**
         * @brief Stop the app
         *
         */
        void Stop();

        /**
         * @brief True until Stop is called. Code that drives the app with RunFrame loops while it is, as Run does.
         */
        [[nodiscard]] bool IsRunning() const;

        /**
         * @brief The phase whose systems are running, init phases and Exit included; empty outside Run, RunFrame and
         * RunExit. It is set before a phase's first system starts and constant until its last one ends, so its parallel
         * and sequential systems all read the same value. With Time's frameCount and tickCount, it lets a package
         * answer by the caller's phase (input edges since the last tick or frame) whatever order packages were
         * installed in.
         */
        [[nodiscard]] std::optional<SchedulePriority> CurrentPhase() const;

        /**
         * @brief Send an event to the event queue. From a system added with AddSystems (run in parallel), the event is
         * held until the system's batch has run, then sent in the order the systems were registered.
         *
         * @tparam TEvent the type of event
         * @param event the event
         */
        template <typename TEvent>
        void SendEvent(const TEvent& event);

        /**
         * @brief Gives the queue of `TEvent` a name, so code that only knows the name can reach the same queue
         * (FindEventQueue). `SendEvent<TEvent>` and the named queue are one queue. False if the name is already given
         * to a different queue. Naming the same queue twice is fine.
         */
        template <typename TEvent>
        bool NameEvent(std::string name);

        /**
         * @brief The queue called `name`, or null. Its events are read and sent as bytes (see IEventQueue).
         */
        [[nodiscard]] IEventQueue* FindEventQueue(std::string_view name) const;

        /**
         * @brief Makes a queue of events that have no C++ type: `size` bytes each, aligned to `alignment` (at most 16),
         * with the same double buffering as every other queue. Null if the name is taken or the size or alignment is
         * unusable.
         */
        IEventQueue* CreateEventQueue(std::string name, std::size_t size, std::size_t alignment);

        /** @brief Removes a queue made by CreateEventQueue, and its name. False if there is none by that name. */
        bool RemoveEventQueue(std::string_view name);

        /**
         * @brief Get the Time object
         *
         * @return const Time& the time
         */
        const Time& GetTime() const;

        Scene& GetActiveScene();

        /**
         * @brief Makes the scene called `name` active at once. A name that does not exist is refused with a logged
         * error. From a system, prefer RequestChangeActiveScene, so no later system in the frame sees the change.
         */
        void ChangeActiveScene(const std::string& name);

        /**
         * @brief Makes an inactive scene called `name` at once. From a sequential system it is safe mid-frame: no
         * system runs on an inactive scene, and a pass over every scene (ForEachScene) that is running does not reach
         * it. Not from a system the scheduler runs in parallel, whose neighbours may be reading the scenes.
         */
        Scene& CreateScene(const std::string& name);

        /**
         * @brief Destroys the scene with this name at once. Other scenes stay where they are, and the active scene
         * stays active. Destroying the active scene is refused with a logged error: change the active scene first.
         * From a system, prefer RequestDestroyScene, so no later system in the frame sees the scene vanish.
         */
        void DestroyScene(const std::string& name);

        /**
         * @brief Whether a scene called `name` exists, active or not. Logs nothing, so a caller can refuse a name that
         * is taken (CreateScene does not) or check one before GetScene.
         */
        [[nodiscard]] bool HasScene(std::string_view name) const;

        Scene& GetScene(const std::string& name);

        /**
         * @brief A scene request to make the scene called `name` active. Scene requests wait, and are applied at the
         * end of the frame, after its last phase, in the order made, so no system sees the active scene change
         * mid-frame. Each is checked at its turn: a name that does not exist then is refused with a logged error, as
         * ChangeActiveScene refuses it, and the requests after it still apply. One made outside a frame, or while the
         * requests are being applied, waits for the end of the next frame; one made in the Exit phase is never
         * applied. From a system the scheduler runs in parallel, a request is held until the system's batch has run,
         * as an event is, so parallel systems' requests arrive in the order the systems were registered.
         */
        void RequestChangeActiveScene(std::string name);

        /**
         * @brief A scene request (see RequestChangeActiveScene) to destroy the scene called `name`. At its turn, the
         * active scene or a name that does not exist is refused with a logged error, as DestroyScene refuses them. So
         * a restart (create a scene, request it active, request the old one destroyed) succeeds in one frame, because
         * the activate lands first.
         */
        void RequestDestroyScene(std::string name);

        /**
         * @brief Calls `func(Scene&)` for every scene, active or not. For code that must reach all the entities there
         * are (a component type that stops existing), not for per-frame work. A scene `func` creates is not visited;
         * `func` must not destroy a scene (request it instead).
         */
        template <typename Func>
        void ForEachScene(Func&& func)
        {
            // By index over the count at the start: a scene created by `func` grows the vector, which would leave a
            // range-for's iterators dangling.
            const std::size_t count = m_scenes.size();
            for (std::size_t i = 0; i < count; ++i)
            {
                assert(m_scenes.size() >= count && "App::ForEachScene: a scene was destroyed during the pass");
                func(*m_scenes[i]);
            }
        }

      private:
        Time m_time;
        Scheduler m_scheduler;
        std::unique_ptr<ILogger> m_logger;
        bool m_running = true;
        bool m_initialized = false;
        // The queues swap only once a tick has run since they last did, so tick readers never miss an event.
        bool m_tickedSinceSwap = false;
        std::optional<SchedulePriority> m_phase;

        // One heap allocation per scene, so creating or destroying a scene never moves another: Entity handles and
        // references to a scene stay valid.
        std::vector<std::unique_ptr<Scene>> m_scenes;
        size_t activeSceneIndex = 0;

        // A scene request made and not yet applied.
        struct SceneRequest
        {
            enum class Kind
            {
                ChangeActive,
                Destroy
            };
            Kind kind;
            std::string name;
        };
        // The scene requests not yet applied, in the order made; applied at the end of the frame.
        std::vector<SceneRequest> m_sceneRequests;
        // Guards m_sceneRequests: a request may come from any thread, held or not.
        std::mutex m_sceneRequestsMutex;

        // Guards the maps of queues below (not the queues): parallel systems look queues up and create them.
        mutable std::mutex m_eventQueuesMutex;

        // this is mutable because GetEventQueue() is const
        mutable std::unordered_map<std::type_index, std::unique_ptr<IEventQueue>> m_eventQueues;

        // Queues known by name: typed queues given a name (owned above) and byte queues made by CreateEventQueue (owned
        // below).
        std::unordered_map<std::string, IEventQueue*> m_namedEventQueues;
        std::unordered_map<std::string, std::unique_ptr<IEventQueue>> m_byteEventQueues;

        // The deleter is chosen where the type is known, so the app stores resources of any type without knowing it.
        using ResourcePtr = std::unique_ptr<void, void (*)(void*)>;

        template <typename T>
        static void DestroyResource(void* resource)
        {
            delete static_cast<T*>(resource);
        }

        // Declared last so resources, which may refer to the app's scenes, queues, workers and logger, end first.
        std::unordered_map<std::type_index, ResourcePtr> m_resources;

        bool BindEventName(std::string name, IEventQueue* queue);

        /** @brief Runs the init phases, the first time only. */
        void InitOnce();

        /** @brief Runs one phase's systems, as the current phase. */
        void RunPhase(SchedulePriority phase);

        /** @brief Swaps every event queue's buffers if a tick ran since the last swap. */
        void UpdateEvents();

        /** @brief The index in m_scenes of the scene called `name`, or none. */
        [[nodiscard]] std::optional<std::size_t> FindScene(std::string_view name) const;

        /** @brief Queues a scene request, or holds it until a parallel system's batch has run. */
        void AddSceneRequest(SceneRequest request);

        /** @brief Applies the scene requests made so far, in the order made, and empties the queue. */
        void ApplySceneRequests();

        /**
         * @brief Get the Event Queue object
         *
         * @tparam TEvent the type of event
         * @return EventQueue<TEvent>& the event queue
         */
        template <typename TEvent>
        EventQueue<TEvent>& GetEventQueue() const;

        template <typename TEvent>
        friend class EventReader;
    };

    /**
     * @brief What a system reads events of one type through: it remembers which events it has already seen, so each
     * reaches it once, including events sent after it last ran (ADR-0012). A system owns its readers, as a member or
     * captured in its lambda; readers are never shared between systems.
     *
     * @tparam TEvent the type of event
     */
    template <typename TEvent>
    class EventReader
    {
      public:
        /**
         * @brief The events of this type sent since this reader last read, oldest first. Each Read moves past what it
         * yields, so the next Read yields only newer events.
         */
        EventRange<TEvent> Read(const App& app)
        {
            return app.GetEventQueue<TEvent>().ReadAfter(m_seen);
        }

      private:
        std::size_t m_seen = NewReaderCursor;
    };

    template <typename TEvent>
    void App::SendEvent(const TEvent& event)
    {
        EventQueue<TEvent>& queue = GetEventQueue<TEvent>();
        Detail::SendOrHold([&queue, event] { queue.Send(event); });
    }

    template <typename TEvent>
    bool App::NameEvent(std::string name)
    {
        return BindEventName(std::move(name), &GetEventQueue<TEvent>());
    }

    template <typename TEvent>
    EventQueue<TEvent>& App::GetEventQueue() const
    {
        auto type = std::type_index(typeid(TEvent));
        const std::lock_guard lock(m_eventQueuesMutex);
        auto it = m_eventQueues.find(type);
        if (it == m_eventQueues.end())
        {
            auto inserted = m_eventQueues.emplace(type, std::make_unique<EventQueue<TEvent>>());
            if (!inserted.second)
            {
                m_logger->Error("Failed to create an event queue for type: " + std::string(typeid(TEvent).name()));
            }
            it = inserted.first;
        }
        return *static_cast<EventQueue<TEvent>*>(it->second.get());
    }

    /**
     * @brief Hangs the app resource type `T`'s doors (AppResourceDoors) on the registered type `description`
     * describes, so App's named doors reach `T` by its name. `T` must be default constructible.
     *
     * @return Whether they were hung; the registry reports a refusal (no type registered under the description's name).
     */
    template <typename T>
    bool AttachAppResource(TypeRegistry& registry, const TypeDescription& description)
    {
        return registry.Attach<AppResourceAttachment>(
            description.name, AppResourceDoors{
                                  .find = [](App& app) -> void* { return app.TryGetResource<T>(); },
                                  .add = [](App& app) -> void* { return &app.AddResource<T>(); },
                                  .remove = [](App& app) { app.RemoveResource<T>(); },
                              });
    }
} // namespace Fenrir
