#pragma once
#include "../Core/LibraryEngine.h"
#include "Theme.h"

namespace cw
{
/** Left side: the five library views, then the folder tree. */
class Sidebar final : public juce::Component
{
public:
    Sidebar();
    ~Sidebar() override;
    void update (const LibraryView&);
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
    void setView (View);

    juce::OwnedArray<ViewButton> views;
    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> rootItem;
    std::shared_ptr<const FolderNode> folders;
    IconButton add { "plus", "Add a folder of samples" };
    View view = View::all;
    juce::String folder;
};
}
