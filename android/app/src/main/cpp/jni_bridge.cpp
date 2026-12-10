// JNI bridge between io.github.hotege.cells.engine.Native and the C++ session.
// Marshalling only; the game lives in session.hpp and the libraries below it.
// No C++ exception may cross into the JVM, hence guarded() around everything.

#include "session.hpp"
#include "svg_export.hpp"

#include <jni.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using cells::android::Session;

// A java.lang.Runnable that can be run from any native thread.
class JavaRunnable {
public:
    JavaRunnable(JNIEnv* env, jobject runnable) {
        if (runnable == nullptr || env->GetJavaVM(&vm_) != JNI_OK) {
            throw std::invalid_argument("jni: a runnable is required");
        }
        const jclass type = env->FindClass("java/lang/Runnable");
        run_ = type ? env->GetMethodID(type, "run", "()V") : nullptr;
        ref_ = run_ ? env->NewGlobalRef(runnable) : nullptr;
        if (ref_ == nullptr) {
            throw std::runtime_error("jni: cannot keep a reference to the runnable");
        }
    }

    // Only destroyed on a Java thread, along with its session.
    ~JavaRunnable() {
        JNIEnv* env = nullptr;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) {
            env->DeleteGlobalRef(ref_);
        }
    }

    JavaRunnable(const JavaRunnable&) = delete;
    JavaRunnable& operator=(const JavaRunnable&) = delete;

    void run() const noexcept {
        JNIEnv* env = nullptr;
        bool attached = false;
        const jint found = vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (found == JNI_EDETACHED) {
#ifdef __ANDROID__
            attached = vm_->AttachCurrentThread(&env, nullptr) == JNI_OK;
#else
            attached = vm_->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr) == JNI_OK;
#endif
            if (!attached) {
                return;
            }
        } else if (found != JNI_OK) {
            return;
        }
        env->CallVoidMethod(ref_, run_);
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
        if (attached) {
            vm_->DetachCurrentThread();
        }
    }

private:
    JavaVM* vm_ = nullptr;
    jobject ref_ = nullptr;
    jmethodID run_ = nullptr;
};

void throwJava(JNIEnv* env, const char* className, const char* message) {
    if (env->ExceptionCheck()) {
        return; // the first exception wins
    }
    const jclass type = env->FindClass(className);
    if (type != nullptr) {
        env->ThrowNew(type, message);
    }
}

// Runs `body`, turning C++ exceptions into Java ones.
template <class Body>
auto guarded(JNIEnv* env, Body&& body) -> decltype(body()) {
    try {
        return body();
    } catch (const std::invalid_argument& error) {
        throwJava(env, "java/lang/IllegalArgumentException", error.what());
    } catch (const std::bad_alloc&) {
        throwJava(env, "java/lang/OutOfMemoryError", "out of native memory");
    } catch (const std::exception& error) {
        throwJava(env, "java/lang/IllegalStateException", error.what());
    } catch (...) {
        throwJava(env, "java/lang/IllegalStateException", "unknown native error");
    }
    return decltype(body())();
}

Session& session(jlong handle) {
    if (handle == 0) {
        throw std::runtime_error("jni: the session is closed");
    }
    return *reinterpret_cast<Session*>(static_cast<std::intptr_t>(handle));
}

cells::BoardOptions boardOptions(jdouble width, jdouble height, jdouble radius, jint attempts,
                                 jint maxScore, jlong seed) {
    cells::BoardOptions options;
    options.width = width;
    options.height = height;
    options.minDistance = radius;
    options.attempts = attempts;
    options.maxScore = maxScore;
    options.seed = static_cast<std::uint64_t>(seed);
    options.minEdgeFraction = cells::android::kMinEdgeFraction;
    return options;
}

jintArray toJava(JNIEnv* env, const std::vector<jint>& values) {
    const jsize size = static_cast<jsize>(values.size());
    const jintArray array = env->NewIntArray(size);
    if (array != nullptr && size > 0) {
        env->SetIntArrayRegion(array, 0, size, values.data());
    }
    return array;
}

jfloatArray toJava(JNIEnv* env, const std::vector<jfloat>& values) {
    const jsize size = static_cast<jsize>(values.size());
    const jfloatArray array = env->NewFloatArray(size);
    if (array != nullptr && size > 0) {
        env->SetFloatArrayRegion(array, 0, size, values.data());
    }
    return array;
}

jdoubleArray toJava(JNIEnv* env, const std::vector<jdouble>& values) {
    const jsize size = static_cast<jsize>(values.size());
    const jdoubleArray array = env->NewDoubleArray(size);
    if (array != nullptr && size > 0) {
        env->SetDoubleArrayRegion(array, 0, size, values.data());
    }
    return array;
}

jbyteArray toJava(JNIEnv* env, const std::vector<jbyte>& values) {
    const jsize size = static_cast<jsize>(values.size());
    const jbyteArray array = env->NewByteArray(size);
    if (array != nullptr && size > 0) {
        env->SetByteArrayRegion(array, 0, size, values.data());
    }
    return array;
}

void append(std::vector<jfloat>& out, const cells::Vec2& point) {
    out.push_back(static_cast<jfloat>(point.x));
    out.push_back(static_cast<jfloat>(point.y));
}

} // namespace

#define CELLS_JNI(type, name) \
    extern "C" JNIEXPORT type JNICALL Java_io_github_hotege_cells_engine_Native_##name

CELLS_JNI(jlong, create)
(JNIEnv* env, jclass, jdouble width, jdouble height, jdouble radius, jint attempts,
 jint maxScore, jlong seed, jlong opponentSeed, jobject ready) {
    return guarded(env, [&] {
        const auto notify = std::make_shared<JavaRunnable>(env, ready);
        auto created = std::make_unique<Session>(
            boardOptions(width, height, radius, attempts, maxScore, seed),
            static_cast<std::uint64_t>(opponentSeed), [notify] { notify->run(); });
        return static_cast<jlong>(reinterpret_cast<std::intptr_t>(created.release()));
    });
}

CELLS_JNI(void, destroy)(JNIEnv* env, jclass, jlong handle) {
    guarded(env, [&] {
        if (handle != 0) {
            delete &session(handle);
        }
    });
}

// width, height, Poisson sites, removed triangles, total score (Board::totalScore())
CELLS_JNI(jdoubleArray, boardInfo)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        const cells::Board& board = session(handle).game().board();
        return toJava(env, std::vector<jdouble>{
                               board.bounds.width, board.bounds.height,
                               static_cast<jdouble>(board.stats.points),
                               static_cast<jdouble>(board.stats.removedTriangles),
                               static_cast<jdouble>(board.totalScore())});
    });
}

// Per edge: ax, ay, bx, by.
CELLS_JNI(jfloatArray, edges)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        const cells::Board& board = session(handle).game().board();
        std::vector<jfloat> out;
        out.reserve(board.edges.size() * 4);
        for (const cells::Edge& edge : board.edges) {
            append(out, edge.a);
            append(out, edge.b);
        }
        return toJava(env, out);
    });
}

// x, y of every cell polygon vertex, cell after cell.
CELLS_JNI(jfloatArray, polygonPoints)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        std::vector<jfloat> out;
        for (const cells::Cell& cell : session(handle).game().board().cells) {
            for (const cells::Vec2& point : cell.polygon) {
                append(out, point);
            }
        }
        return toJava(env, out);
    });
}

// cells + 1 entries: the first vertex of each cell in polygonPoints.
CELLS_JNI(jintArray, cellOffsets)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        std::vector<jint> out{0};
        for (const cells::Cell& cell : session(handle).game().board().cells) {
            out.push_back(out.back() + static_cast<jint>(cell.polygon.size()));
        }
        return toJava(env, out);
    });
}

CELLS_JNI(jfloatArray, cellLabels)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        std::vector<jfloat> out;
        for (const cells::Cell& cell : session(handle).game().board().cells) {
            append(out, cells::polygonCentroid(cell.polygon));
        }
        return toJava(env, out);
    });
}

CELLS_JNI(jintArray, cellScores)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        std::vector<jint> out;
        for (const cells::Cell& cell : session(handle).game().board().cells) {
            out.push_back(cell.score);
        }
        return toJava(env, out);
    });
}

// Per cell: 1 for a dead cell (Cell::dead()), else 0.
CELLS_JNI(jbyteArray, cellDead)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        std::vector<jbyte> out;
        for (const cells::Cell& cell : session(handle).game().board().cells) {
            out.push_back(cell.dead() ? 1 : 0);
        }
        return toJava(env, out);
    });
}

// Collapsed degenerate edges, per segment: ax, ay, bx, by.
CELLS_JNI(jfloatArray, walls)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        std::vector<jfloat> out;
        for (const cells::Segment& segment : session(handle).game().board().collapsedSegments) {
            append(out, segment.a);
            append(out, segment.b);
        }
        return toJava(env, out);
    });
}

// Layout shared with GameState.java.
CELLS_JNI(jintArray, state)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        const Session& current = session(handle);
        const cells::Game& game = current.game();
        return toJava(env, std::vector<jint>{game.currentPlayer(), game.score(1), game.score(2),
                                             game.remainingEdges(), game.closedCellCount(),
                                             game.isOver() ? 1 : 0, game.winner(),
                                             current.thinking() ? 1 : 0,
                                             current.computersTurn() ? 1 : 0});
    });
}

CELLS_JNI(jbyteArray, edgeConnected)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        const cells::Game& game = session(handle).game();
        const int count = static_cast<int>(game.board().edges.size());
        std::vector<jbyte> out(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            out[static_cast<std::size_t>(i)] = game.edgeConnected(i) ? 1 : 0;
        }
        return toJava(env, out);
    });
}

CELLS_JNI(jbyteArray, cellOwners)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        const cells::Game& game = session(handle).game();
        const int count = static_cast<int>(game.board().cells.size());
        std::vector<jbyte> out(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            out[static_cast<std::size_t>(i)] = static_cast<jbyte>(game.cellOwner(i));
        }
        return toJava(env, out);
    });
}

CELLS_JNI(jint, lastEdge)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] { return static_cast<jint>(session(handle).lastEdge()); });
}

CELLS_JNI(jintArray, history)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        const std::vector<int>& edges = session(handle).history();
        return toJava(env, std::vector<jint>(edges.begin(), edges.end()));
    });
}

CELLS_JNI(jboolean, replay)(JNIEnv* env, jclass, jlong handle, jintArray edges) {
    return guarded(env, [&]() -> jboolean {
        if (edges == nullptr) {
            throw std::invalid_argument("jni: no moves to replay");
        }
        std::vector<jint> moves(static_cast<std::size_t>(env->GetArrayLength(edges)));
        if (!moves.empty()) {
            env->GetIntArrayRegion(edges, 0, static_cast<jsize>(moves.size()), moves.data());
        }
        const bool done = session(handle).replay(std::vector<int>(moves.begin(), moves.end()));
        return done ? JNI_TRUE : JNI_FALSE;
    });
}

// status, player, edge, closed cells, points, extra turn, game over; null while
// it is the computer's turn. Layout shared with MoveInfo.java.
CELLS_JNI(jintArray, play)(JNIEnv* env, jclass, jlong handle, jint edgeId) {
    return guarded(env, [&]() -> jintArray {
        const auto result = session(handle).playByHand(edgeId);
        if (!result) {
            return nullptr;
        }
        return toJava(env, std::vector<jint>{static_cast<jint>(result->status), result->player,
                                             result->edgeId,
                                             static_cast<jint>(result->closedCells.size()),
                                             result->pointsGained, result->extraTurn ? 1 : 0,
                                             result->gameOver ? 1 : 0});
    });
}

CELLS_JNI(void, configure)
(JNIEnv* env, jclass, jlong handle, jboolean seat1, jboolean seat2, jint level,
 jdouble thinkSeconds, jint threads, jint minMoveMillis) {
    guarded(env, [&] {
        using Level = cells::app::ComputerPlayer::Level;
        if (level < 0 || level > static_cast<jint>(Level::Search) || !(thinkSeconds >= 0.001) ||
            !(thinkSeconds <= 3600.0) || threads < 0 || threads > 1024 || minMoveMillis < 0) {
            throw std::invalid_argument("jni: opponent settings are out of range");
        }
        cells::app::Opponent::Settings settings;
        settings.seat1 = seat1 == JNI_TRUE;
        settings.seat2 = seat2 == JNI_TRUE;
        settings.level = static_cast<Level>(level);
        settings.thinkSeconds = thinkSeconds;
        settings.threads = static_cast<unsigned>(threads);
        settings.minMoveTime = std::chrono::milliseconds(minMoveMillis);
        session(handle).configure(settings);
    });
}

CELLS_JNI(void, resume)(JNIEnv* env, jclass, jlong handle) {
    guarded(env, [&] { session(handle).resume(); });
}

CELLS_JNI(void, stop)(JNIEnv* env, jclass, jlong handle) {
    guarded(env, [&] { session(handle).stop(); });
}

// The computer's move, or null when it has none to report. Layout shared with
// MoveInfo.java.
CELLS_JNI(jdoubleArray, update)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&]() -> jdoubleArray {
        const auto report = session(handle).update();
        if (!report) {
            return nullptr;
        }
        if (!report->error.empty()) {
            throw std::runtime_error(report->error);
        }
        const cells::MoveResult& move = report->move;
        const cells::mc::SearchResult& search = report->search;
        const double margin =
            search.moves.empty() ? 0.0 : search.moves.front().stats.margin.mean();
        return toJava(env, std::vector<jdouble>{
                               static_cast<jdouble>(move.player),
                               static_cast<jdouble>(move.edgeId),
                               static_cast<jdouble>(move.closedCells.size()),
                               static_cast<jdouble>(move.pointsGained),
                               move.extraTurn ? 1.0 : 0.0,
                               move.gameOver ? 1.0 : 0.0,
                               static_cast<jdouble>(report->turnEdges),
                               static_cast<jdouble>(report->turnPoints),
                               static_cast<jdouble>(report->level),
                               static_cast<jdouble>(search.moves.size()),
                               static_cast<jdouble>(search.rollouts),
                               search.seconds,
                               margin});
    });
}

// The current position as an SVG document, UTF-8 encoded.
CELLS_JNI(jbyteArray, svg)(JNIEnv* env, jclass, jlong handle) {
    return guarded(env, [&] {
        const std::string text = cells::svg::render(session(handle).game(), "Cells for Android");
        return toJava(env, std::vector<jbyte>(text.begin(), text.end()));
    });
}
