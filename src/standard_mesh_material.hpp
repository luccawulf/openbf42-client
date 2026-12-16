// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include "level_textures.hpp"
namespace bf {
struct ShaderScriptToken {std::string text;size_t line=1;};
// TokenStream::init0x23220c: quotes toggle whitespace grouping; separators
// still split within quotes, and empty quote pairs do not create a token.
std::vector<ShaderScriptToken> originalShaderScriptTokens(const std::string&);
// ShaderParser::load finishes every subshader in file order, including ones
// absent from the requesting mesh. StandardMeshShaderBuilder::endShader asks
// TextureManager to load each nonempty, correctly typed texture property.
// Duplicates are retained; only the actual TextureManager decides cache hits.
// This projects one successfully loaded StandardMesh/Default .rs file, not a
// level's file/cache/allocation ordering. Unknown builders remain unsupported.
std::vector<std::string> originalStandardMeshTextureRequests(const std::string&);
struct OriginalStandardMeshShaderDeclaration {
    std::string name;
    std::string texture; // Empty means original null texture, not defaultTexture.
};
// File-cache projection also registers PatchTerrain Mask/Single/Water names.
// Those builders perform no named texture requests at endShader.
std::vector<OriginalStandardMeshShaderDeclaration> originalStandardMeshShaderDeclarations(const std::string&);
// A level may provide an explicit material override for a shared mesh.
std::string standardMeshMaterialPath(const Vfs&,const std::string& levelPrefix,const std::string& scriptPath);
// Shared bounded StandardMesh/Default projection. Retains authored texture and
// established render flags; lighting/environment-map execution stays separate.
void applyStandardMeshMaterialScript(Mesh&,Vfs&,const LevelTexturePaths&,const std::string&);
}
