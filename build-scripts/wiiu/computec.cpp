// Copyright (c) 2026 n3kosempai
// SPDX-License-Identifier: Zlib
//
// wiiu-computec: GLSL compute shader -> .gsh (GFD 7.1, compute blocks 14/15), using the CafeGLSL 'wiiu' fork as a library.
//   computec <in.comp> <out.gsh>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include "gfd.h"

int main(int argc, char **argv)
{
   if (argc != 3) {
      fprintf(stderr, "usage: %s <in.comp> <out.gsh>\n", argv[0]);
      return 1;
   }
   std::ifstream in(argv[1]);
   if (!in) {
      fprintf(stderr, "computec: cannot read %s\n", argv[1]);
      return 1;
   }
   std::stringstream source;
   source << in.rdbuf();

   static char log[16 * 1024];
   InitGLSLCompiler();
   GLSLComputeShader *cs = nullptr;
   if (CompileComputeShader(source.str().c_str(), &cs, log, sizeof(log), GLSL_COMPILER_FLAG_NONE) == GLSL_SHADER_MODE_ERROR) {
      fprintf(stderr, "computec: %s: compilation failed\n%s\n", argv[1], log);
      DestroyGLSLCompiler();
      return 2;
   }

   GFDFile file;
   file.computeShaders.push_back(&cs->shader);
   const bool ok = WriteGFD(file, argv[2]);
   const GX2ComputeShader &s = cs->shader;
   printf("%s: %u bytes of code, work group %ux%ux%u, %u resource(s), %u uniform block(s), %u sampler(s)\n", argv[2], s.size,
          s.workGroupSizeX, s.workGroupSizeY, s.workGroupSizeZ, cs->resourceCount, s.uniformBlockCount, s.samplerVarCount);
   for (uint32_t i = 0; i < cs->resourceCount; i++) {
      const GLSLComputeResource &r = cs->resources[i];
      printf("  binding %u: %s,%s%s\n", r.binding, r.kind == GLSL_COMPUTE_BUFFER ? "buffer" : "image", r.read ? " read" : "",
             r.write ? " write" : "");
   }
   FreeComputeShader(cs);
   DestroyGLSLCompiler();
   if (!ok)
      fprintf(stderr, "computec: cannot write %s\n", argv[2]);
   return ok ? 0 : 1;
}
