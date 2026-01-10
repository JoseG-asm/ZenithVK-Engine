package com.mcdev.zenithengine.ui.dialogs

import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.progressindicator.LinearProgressIndicator
import com.google.android.material.textview.MaterialTextView
import android.content.Context
import android.view.LayoutInflater
import android.app.Dialog
import android.os.Bundle
import androidx.fragment.app.DialogFragment

import com.mcdev.zenithengine.R
import com.mcdev.zenithengine.databinding.LayoutSelectEngineModeBinding
import kotlinx.coroutines.selects.SelectClause

interface IDialogProgress {
    fun showDialog()
    fun onProgress(_progress: Int)
    fun onComplete(_state: Boolean)
}

class DialogFactory(var _context: Context) : DialogFragment() {

    private lateinit var binding: LayoutSelectEngineModeBinding

    override fun onCreateDialog(savedInstanceState: Bundle?): Dialog {
        binding = LayoutSelectEngineModeBinding.inflate(layoutInflater)
        isCancelable = false
        return MaterialAlertDialogBuilder(_context)
            .setTitle(requireArguments().getString(TITLE))
            .setView(binding.root)
            .create()
    }

    fun dismissDialog() {
        dismiss()
    }


    companion object {
        const val TITLE = "Title"

        fun newInstance(context: Context, title: String): DialogFactory {
            val frag = DialogFactory(context)
            val args = Bundle()
            args.putString(TITLE, title)
            frag.arguments = args
            return frag
        }
    }
}