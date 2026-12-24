#pragma once
#include "LibraryModel.h"
#include "Theme.h"

namespace cw
{
/** Left side: the five library views, then the folder tree. */
class Sidebar final : public juce::Component
{
public:
    Sidebar();
    ~Sidebar() override;
    void update (const LibraryModel&, const juce::StringArray& roots);
    void selectAllFolders();
    View getView() const                { return view; }
    juce::String getFolder() const      { return folder; }

    std::function<void()> onChange, onAddFolder;
    std::function<void (juce::String)> onRemoveRoot;

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    class ViewButton;
    class FolderItem;
    void choose (const juce::String& path);

    juce::OwnedArray<ViewButton> views;
    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> rootItem;
    std::unique_ptr<FolderNode> folders;
    IconButton add { "plus", "Add a folder of samples" };
    View view = View::all;
    juce::String folder, shape;
};
}
