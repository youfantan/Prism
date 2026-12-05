#include <iostream>

#include "../include/graph/render_graph.h"

using namespace Prism;

int main() {
    RenderGraph graph;
    graph.Build([&](RenderGraphContext& ctx) {
        ctx.DeclarePersistResource()
    });
}
